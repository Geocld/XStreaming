//! Bounded PCM ingress and renderer-independent analyzer worker.

use super::{dfo_r2_15_c1, Analyzer};
use std::io;
use std::mem;
#[cfg(any(target_os = "android", test))]
use std::ops::Range;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, TryLockError};
use std::thread::{self, JoinHandle, Thread};
use std::time::{Duration, Instant};

pub const QUEUE_SLOT_COUNT: usize = 16;
pub const QUEUE_SLOT_BYTES: usize = 64 * 1024;
pub const MAX_QUEUED_DURATION_US: u64 = 100_000;
pub const STALE_OUTPUT_MS: u64 = 50;
pub const STALE_RESET_MS: u64 = 120;

const MAX_SAMPLE_RATE: u32 = 192_000;
const MIN_SAMPLE_RATE: u32 = 8_000;
const MAX_CHANNELS: u16 = 8;
const WORKER_IDLE_POLL_MS: u64 = 10;
// Xbox WebRTC playback PCM is substantially hotter than Dfo's desktop capture
// calibration. Analyze it at -18.06 dB so the existing 180..1200 mask range
// remains meaningful without changing the frozen Dfo analyzer or output driver.
const XBOX_PCM_ANALYSIS_GAIN: f32 = 0.125;
const PCM_I16_SCALE: f32 = 32768.0;
const FINAL_OUTPUT_DEAD_ZONE: f32 = 0.08;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(i32)]
pub enum PcmEncoding {
    PcmI16Le = 1,
    PcmF32Le = 2,
}

impl PcmEncoding {
    pub fn from_code(value: i32) -> Option<Self> {
        match value {
            1 => Some(Self::PcmI16Le),
            2 => Some(Self::PcmF32Le),
            _ => None,
        }
    }

    fn bytes_per_sample(self) -> usize {
        match self {
            Self::PcmI16Le => 2,
            Self::PcmF32Le => 4,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PcmFormat {
    pub sample_rate: u32,
    pub channels: u16,
    pub encoding: PcmEncoding,
}

impl PcmFormat {
    pub fn new(sample_rate: u32, channels: u16, encoding: PcmEncoding) -> Option<Self> {
        if !(MIN_SAMPLE_RATE..=MAX_SAMPLE_RATE).contains(&sample_rate)
            || channels == 0
            || channels > MAX_CHANNELS
        {
            return None;
        }
        Some(Self {
            sample_rate,
            channels,
            encoding,
        })
    }

    fn frame_bytes(self) -> usize {
        self.encoding.bytes_per_sample() * self.channels as usize
    }

    fn describe(self, byte_len: usize) -> Result<(usize, u64), OfferResult> {
        let frame_bytes = self.frame_bytes();
        if byte_len == 0 || byte_len % frame_bytes != 0 {
            return Err(OfferResult::Misaligned);
        }
        let frames = byte_len / frame_bytes;
        let duration_us = (frames as u64 * 1_000_000) / self.sample_rate as u64;
        if duration_us == 0 || duration_us > MAX_QUEUED_DURATION_US {
            return Err(OfferResult::TooLarge);
        }
        Ok((frames, duration_us))
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(i32)]
pub enum OfferResult {
    Accepted = 0,
    AcceptedDroppedOldest = 1,
    Stopped = -1,
    StaleGeneration = -2,
    InvalidFormat = -3,
    Misaligned = -4,
    TooLarge = -5,
    Busy = -6,
}

impl OfferResult {
    pub fn code(self) -> i32 {
        self as i32
    }
}

#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct OutputSnapshot {
    pub generation: u64,
    pub sequence: u32,
    pub left: f32,
    pub right: f32,
}

impl OutputSnapshot {
    pub fn is_active(self) -> bool {
        self.left > 0.0 || self.right > 0.0
    }

    /// JNI-friendly layout: sequence[47:17], active[16], right[15:8], left[7:0].
    pub fn packed_levels(self) -> u64 {
        let left = (self.left.clamp(0.0, 1.0) * 100.0).round() as u64;
        let right = (self.right.clamp(0.0, 1.0) * 100.0).round() as u64;
        let active = u64::from(self.is_active());
        ((self.sequence as u64 & 0x7fff_ffff) << 17) | (active << 16) | (right << 8) | left
    }
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct WorkerStats {
    pub accepted_chunks: u64,
    pub dropped_oldest_chunks: u64,
    pub busy_drops: u64,
    pub rejected_chunks: u64,
    pub processed_ticks: u64,
    pub resets: u64,
}

#[derive(Debug, Clone, Copy)]
struct ChunkMeta {
    generation: u64,
    reset_epoch: u64,
    format: PcmFormat,
    frames: usize,
    duration_us: u64,
}

struct PcmSlot {
    data: Vec<u8>,
    meta: Option<ChunkMeta>,
}

impl PcmSlot {
    fn new() -> Self {
        Self {
            data: Vec::with_capacity(QUEUE_SLOT_BYTES),
            meta: None,
        }
    }
}

struct FixedPcmQueue {
    slots: Vec<PcmSlot>,
    head: usize,
    len: usize,
    queued_duration_us: u64,
}

impl FixedPcmQueue {
    fn new() -> Self {
        Self {
            slots: (0..QUEUE_SLOT_COUNT).map(|_| PcmSlot::new()).collect(),
            head: 0,
            len: 0,
            queued_duration_us: 0,
        }
    }

    fn clear(&mut self) {
        for slot in &mut self.slots {
            slot.data.clear();
            slot.meta = None;
        }
        self.head = 0;
        self.len = 0;
        self.queued_duration_us = 0;
    }

    fn drop_oldest(&mut self) -> bool {
        if self.len == 0 {
            return false;
        }
        let slot = &mut self.slots[self.head];
        if let Some(meta) = slot.meta.take() {
            self.queued_duration_us = self.queued_duration_us.saturating_sub(meta.duration_us);
        }
        slot.data.clear();
        self.head = (self.head + 1) % self.slots.len();
        self.len -= 1;
        true
    }

    fn push(&mut self, bytes: &[u8], meta: ChunkMeta) -> Result<bool, OfferResult> {
        if bytes.len() > QUEUE_SLOT_BYTES || meta.duration_us > MAX_QUEUED_DURATION_US {
            return Err(OfferResult::TooLarge);
        }
        let mut dropped = false;
        while self.len == self.slots.len()
            || self
                .queued_duration_us
                .checked_add(meta.duration_us)
                .is_none_or(|duration| duration > MAX_QUEUED_DURATION_US)
        {
            if !self.drop_oldest() {
                return Err(OfferResult::TooLarge);
            }
            dropped = true;
        }
        let tail = (self.head + self.len) % self.slots.len();
        let slot = &mut self.slots[tail];
        debug_assert!(slot.meta.is_none());
        slot.data.clear();
        slot.data.extend_from_slice(bytes);
        slot.meta = Some(meta);
        self.len += 1;
        self.queued_duration_us += meta.duration_us;
        Ok(dropped)
    }

    fn pop_into(&mut self, destination: &mut Vec<u8>) -> Option<ChunkMeta> {
        if self.len == 0 {
            return None;
        }
        let slot = &mut self.slots[self.head];
        let meta = slot.meta.take()?;
        debug_assert!(destination.is_empty());
        mem::swap(destination, &mut slot.data);
        self.queued_duration_us = self.queued_duration_us.saturating_sub(meta.duration_us);
        self.head = (self.head + 1) % self.slots.len();
        self.len -= 1;
        Some(meta)
    }
}

struct AtomicOutput {
    generation: AtomicU64,
    sequence: AtomicU32,
    left_bits: AtomicU32,
    right_bits: AtomicU32,
}

impl AtomicOutput {
    fn new(generation: u64) -> Self {
        Self {
            generation: AtomicU64::new(generation),
            sequence: AtomicU32::new(0),
            left_bits: AtomicU32::new(0.0_f32.to_bits()),
            right_bits: AtomicU32::new(0.0_f32.to_bits()),
        }
    }

    fn publish(&self, generation: u64, left: f32, right: f32) {
        let sequence = loop {
            let current = self.sequence.load(Ordering::Acquire);
            if current & 1 != 0 {
                std::hint::spin_loop();
                continue;
            }
            if self
                .sequence
                .compare_exchange_weak(
                    current,
                    current.wrapping_add(1),
                    Ordering::AcqRel,
                    Ordering::Acquire,
                )
                .is_ok()
            {
                break current;
            }
        };
        self.generation.store(generation, Ordering::Relaxed);
        self.left_bits.store(left.to_bits(), Ordering::Relaxed);
        self.right_bits.store(right.to_bits(), Ordering::Relaxed);
        self.sequence
            .store(sequence.wrapping_add(2), Ordering::Release);
    }

    fn clear(&self, generation: u64) {
        self.publish(generation, 0.0, 0.0);
    }

    fn load(&self, expected_generation: u64) -> OutputSnapshot {
        loop {
            let sequence = self.sequence.load(Ordering::Acquire);
            if sequence & 1 != 0 {
                std::hint::spin_loop();
                continue;
            }
            let generation = self.generation.load(Ordering::Relaxed);
            let left = f32::from_bits(self.left_bits.load(Ordering::Relaxed));
            let right = f32::from_bits(self.right_bits.load(Ordering::Relaxed));
            if self.sequence.load(Ordering::Acquire) != sequence {
                continue;
            }
            if generation != expected_generation {
                return OutputSnapshot {
                    generation: expected_generation,
                    sequence,
                    left: 0.0,
                    right: 0.0,
                };
            }
            return OutputSnapshot {
                generation,
                sequence,
                left,
                right,
            };
        }
    }
}

struct Shared {
    queue: Mutex<FixedPcmQueue>,
    running: AtomicBool,
    healthy: AtomicBool,
    #[cfg(test)]
    panic_requested: AtomicBool,
    generation: AtomicU64,
    mask_threshold: AtomicU32,
    reset_epoch: AtomicU64,
    discontinuity: AtomicBool,
    output: AtomicOutput,
    accepted_chunks: AtomicU64,
    dropped_oldest_chunks: AtomicU64,
    busy_drops: AtomicU64,
    rejected_chunks: AtomicU64,
    processed_ticks: AtomicU64,
    resets: AtomicU64,
}

impl Shared {
    fn new(generation: u64, mask_threshold: u32) -> Self {
        Self {
            queue: Mutex::new(FixedPcmQueue::new()),
            running: AtomicBool::new(true),
            healthy: AtomicBool::new(true),
            #[cfg(test)]
            panic_requested: AtomicBool::new(false),
            generation: AtomicU64::new(generation),
            mask_threshold: AtomicU32::new(mask_threshold.clamp(0, 1200)),
            reset_epoch: AtomicU64::new(1),
            discontinuity: AtomicBool::new(false),
            output: AtomicOutput::new(generation),
            accepted_chunks: AtomicU64::new(0),
            dropped_oldest_chunks: AtomicU64::new(0),
            busy_drops: AtomicU64::new(0),
            rejected_chunks: AtomicU64::new(0),
            processed_ticks: AtomicU64::new(0),
            resets: AtomicU64::new(0),
        }
    }

    fn publish(&self, generation: u64, reset_epoch: u64, left: f32, right: f32) {
        if self.running.load(Ordering::Acquire)
            && self.generation.load(Ordering::Acquire) == generation
            && self.reset_epoch.load(Ordering::Acquire) == reset_epoch
            && !self.discontinuity.load(Ordering::Acquire)
        {
            self.output.publish(generation, left, right);
            self.processed_ticks.fetch_add(1, Ordering::Relaxed);
        }
    }

    fn stats(&self) -> WorkerStats {
        WorkerStats {
            accepted_chunks: self.accepted_chunks.load(Ordering::Relaxed),
            dropped_oldest_chunks: self.dropped_oldest_chunks.load(Ordering::Relaxed),
            busy_drops: self.busy_drops.load(Ordering::Relaxed),
            rejected_chunks: self.rejected_chunks.load(Ordering::Relaxed),
            processed_ticks: self.processed_ticks.load(Ordering::Relaxed),
            resets: self.resets.load(Ordering::Relaxed),
        }
    }
}

pub struct AudioHapticsWorker {
    shared: Arc<Shared>,
    worker_thread: Thread,
    join_handle: Option<JoinHandle<()>>,
}

impl AudioHapticsWorker {
    pub fn new(generation: u64, mask_threshold: u32) -> Self {
        Self::try_new(generation, mask_threshold)
            .expect("AudioHapticsWorker thread creation failed")
    }

    pub fn try_new(generation: u64, mask_threshold: u32) -> io::Result<Self> {
        let shared = Arc::new(Shared::new(generation, mask_threshold));
        let worker_shared = shared.clone();
        let join_handle = thread::Builder::new()
            .name("AudioHapticsWorker".to_owned())
            .spawn(move || worker_entry(worker_shared))?;
        let worker_thread = join_handle.thread().clone();
        Ok(Self {
            shared,
            worker_thread,
            join_handle: Some(join_handle),
        })
    }

    pub fn configure(&self, generation: u64, mask_threshold: u32) {
        self.shared
            .mask_threshold
            .store(mask_threshold.clamp(0, 1200), Ordering::Release);
        if self.shared.generation.load(Ordering::Acquire) != generation {
            self.request_reset(generation);
        }
        self.worker_thread.unpark();
    }

    pub fn reset(&self, generation: u64) {
        self.request_reset(generation);
        self.worker_thread.unpark();
    }

    fn request_reset(&self, generation: u64) {
        self.shared.generation.store(generation, Ordering::Release);
        self.shared.reset_epoch.fetch_add(1, Ordering::AcqRel);
        self.shared.discontinuity.store(false, Ordering::Release);
        self.shared.output.clear(generation);
        if let Ok(mut queue) = self.shared.queue.try_lock() {
            queue.clear();
        }
    }

    pub fn offer_pcm(&self, generation: u64, format: PcmFormat, bytes: &[u8]) -> OfferResult {
        if !self.shared.running.load(Ordering::Acquire)
            || !self.shared.healthy.load(Ordering::Acquire)
        {
            return OfferResult::Stopped;
        }
        if self.shared.generation.load(Ordering::Acquire) != generation {
            self.shared.rejected_chunks.fetch_add(1, Ordering::Relaxed);
            return OfferResult::StaleGeneration;
        }
        let (frames, duration_us) = match format.describe(bytes.len()) {
            Ok(description) => description,
            Err(result) => {
                self.shared.rejected_chunks.fetch_add(1, Ordering::Relaxed);
                return result;
            }
        };
        if bytes.len() > QUEUE_SLOT_BYTES {
            self.shared.rejected_chunks.fetch_add(1, Ordering::Relaxed);
            return OfferResult::TooLarge;
        }
        let reset_epoch = self.shared.reset_epoch.load(Ordering::Acquire);
        let meta = ChunkMeta {
            generation,
            reset_epoch,
            format,
            frames,
            duration_us,
        };
        let result = match self.shared.queue.try_lock() {
            Ok(mut queue) => match queue.push(bytes, meta) {
                Ok(dropped) => {
                    self.shared.accepted_chunks.fetch_add(1, Ordering::Relaxed);
                    if dropped {
                        self.shared
                            .dropped_oldest_chunks
                            .fetch_add(1, Ordering::Relaxed);
                        self.shared.discontinuity.store(true, Ordering::Release);
                        OfferResult::AcceptedDroppedOldest
                    } else {
                        OfferResult::Accepted
                    }
                }
                Err(result) => {
                    self.shared.rejected_chunks.fetch_add(1, Ordering::Relaxed);
                    result
                }
            },
            Err(TryLockError::WouldBlock) => {
                self.shared.busy_drops.fetch_add(1, Ordering::Relaxed);
                self.shared.discontinuity.store(true, Ordering::Release);
                OfferResult::Busy
            }
            Err(TryLockError::Poisoned(_)) => {
                self.shared.rejected_chunks.fetch_add(1, Ordering::Relaxed);
                self.shared.discontinuity.store(true, Ordering::Release);
                OfferResult::Stopped
            }
        };
        self.worker_thread.unpark();
        result
    }

    pub fn latest_output(&self, generation: u64) -> OutputSnapshot {
        if self.shared.generation.load(Ordering::Acquire) != generation {
            return OutputSnapshot {
                generation,
                ..OutputSnapshot::default()
            };
        }
        self.shared.output.load(generation)
    }

    pub fn stats(&self) -> WorkerStats {
        self.shared.stats()
    }

    pub fn is_healthy(&self) -> bool {
        self.shared.healthy.load(Ordering::Acquire)
    }

    #[cfg(test)]
    fn panic_worker_for_test(&self) {
        self.shared.panic_requested.store(true, Ordering::Release);
        self.worker_thread.unpark();
    }
}

impl Drop for AudioHapticsWorker {
    fn drop(&mut self) {
        self.shared.running.store(false, Ordering::Release);
        self.shared
            .output
            .clear(self.shared.generation.load(Ordering::Acquire));
        self.worker_thread.unpark();
        if let Some(join_handle) = self.join_handle.take() {
            let _ = join_handle.join();
        }
    }
}

struct Processor {
    format: Option<PcmFormat>,
    analyzer: Option<Analyzer>,
    tick_frames: usize,
    frames_in_tick: usize,
    left_sq: f32,
    right_sq: f32,
    now_ms: u64,
}

impl Processor {
    fn new() -> Self {
        Self {
            format: None,
            analyzer: None,
            tick_frames: 0,
            frames_in_tick: 0,
            left_sq: 0.0,
            right_sq: 0.0,
            now_ms: 1000,
        }
    }

    fn reset(&mut self) {
        self.format = None;
        self.analyzer = None;
        self.tick_frames = 0;
        self.frames_in_tick = 0;
        self.left_sq = 0.0;
        self.right_sq = 0.0;
        self.now_ms = 1000;
    }

    fn ensure_format(&mut self, format: PcmFormat) -> bool {
        if self.format == Some(format) {
            return false;
        }
        self.reset();
        self.format = Some(format);
        self.tick_frames = (format.sample_rate / 100).max(1) as usize;
        self.analyzer = Some(Analyzer::new(format.sample_rate as f32));
        true
    }

    fn consume(&mut self, shared: &Shared, meta: ChunkMeta, bytes: &[u8]) -> bool {
        debug_assert_eq!(bytes.len() / meta.format.frame_bytes(), meta.frames);
        if self.ensure_format(meta.format) {
            shared.output.clear(meta.generation);
        }
        let frame_bytes = meta.format.frame_bytes();
        let sample_bytes = meta.format.encoding.bytes_per_sample();
        for frame in bytes.chunks_exact(frame_bytes) {
            let mut mono = 0.0_f32;
            let mut left = 0.0_f32;
            let mut right = 0.0_f32;
            for channel in 0..meta.format.channels as usize {
                let offset = channel * sample_bytes;
                let sample =
                    decode_sample(meta.format.encoding, &frame[offset..offset + sample_bytes])
                        * XBOX_PCM_ANALYSIS_GAIN;
                if !sample.is_finite() {
                    self.reset();
                    shared.output.clear(meta.generation);
                    return false;
                }
                if channel == 0 {
                    left = sample;
                }
                if channel == 1 {
                    right = sample;
                }
                mono += sample;
            }
            mono /= meta.format.channels as f32;
            if meta.format.channels == 1 {
                right = left;
            }
            let analyzer = self.analyzer.as_mut().expect("format creates analyzer");
            analyzer.push(mono);
            self.left_sq += left * left;
            self.right_sq += right * right;
            self.frames_in_tick += 1;
            if self.frames_in_tick == self.tick_frames {
                let count = self.tick_frames as f32;
                let left_rms = (self.left_sq / count).sqrt();
                let right_rms = (self.right_sq / count).sqrt();
                let pan = stereo_pan(left_rms, right_rms);
                analyzer.set_pan(pan.0, pan.1);
                self.now_ms += 10;
                let profile = dfo_r2_15_c1(shared.mask_threshold.load(Ordering::Acquire));
                let output = analyzer.process(self.now_ms, &profile);
                // Dfo C can add an event envelope even when its base A/B mapping is
                // below mask_threshold. Keep feeding C for history, but do not let
                // that additive path bypass XStreaming's user-facing PCM gate.
                let pcm_rms = left_rms.max(right_rms) * PCM_I16_SCALE;
                let gate_open = pcm_rms >= output.threshold_eff;
                let mut left = if gate_open {
                    (output.level_l * pan.0).clamp(0.0, 1.0)
                } else {
                    0.0
                };
                let mut right = if gate_open {
                    (output.level_r * pan.1).clamp(0.0, 1.0)
                } else {
                    0.0
                };
                if left < FINAL_OUTPUT_DEAD_ZONE {
                    left = 0.0;
                }
                if right < FINAL_OUTPUT_DEAD_ZONE {
                    right = 0.0;
                }
                if left.is_finite() && right.is_finite() {
                    shared.publish(meta.generation, meta.reset_epoch, left, right);
                } else {
                    shared.output.clear(meta.generation);
                }
                self.frames_in_tick = 0;
                self.left_sq = 0.0;
                self.right_sq = 0.0;
            }
        }
        true
    }
}

fn decode_sample(encoding: PcmEncoding, bytes: &[u8]) -> f32 {
    match encoding {
        PcmEncoding::PcmI16Le => i16::from_le_bytes([bytes[0], bytes[1]]) as f32 / 32768.0,
        PcmEncoding::PcmF32Le => f32::from_le_bytes([bytes[0], bytes[1], bytes[2], bytes[3]]),
    }
}

fn stereo_pan(left_rms: f32, right_rms: f32) -> (f32, f32) {
    let sum = left_rms + right_rms;
    if sum > 1e-6 {
        (
            (2.0 * left_rms / sum).clamp(0.6, 1.4),
            (2.0 * right_rms / sum).clamp(0.6, 1.4),
        )
    } else {
        (1.0, 1.0)
    }
}

#[cfg(any(target_os = "android", test))]
pub(crate) fn checked_buffer_range(
    capacity: usize,
    offset: i64,
    length: i64,
) -> Option<Range<usize>> {
    let start = usize::try_from(offset).ok()?;
    let length = usize::try_from(length).ok()?;
    let end = start.checked_add(length)?;
    (end <= capacity).then_some(start..end)
}

fn worker_entry(shared: Arc<Shared>) {
    let result = catch_unwind(AssertUnwindSafe(|| worker_loop(shared.clone())));
    if result.is_err() {
        shared.healthy.store(false, Ordering::Release);
        shared.running.store(false, Ordering::Release);
        shared
            .output
            .clear(shared.generation.load(Ordering::Acquire));
    }
}

fn worker_loop(shared: Arc<Shared>) {
    let mut processor = Processor::new();
    let mut scratch = Vec::with_capacity(QUEUE_SLOT_BYTES);
    let mut observed_reset = shared.reset_epoch.load(Ordering::Acquire);
    let mut last_pcm: Option<Instant> = None;
    let mut stale_cleared = false;
    let mut stale_reset = false;

    while shared.running.load(Ordering::Acquire) {
        #[cfg(test)]
        if shared.panic_requested.swap(false, Ordering::AcqRel) {
            panic!("injected audio haptics worker failure");
        }
        let reset_epoch = shared.reset_epoch.load(Ordering::Acquire);
        if reset_epoch != observed_reset {
            observed_reset = reset_epoch;
            processor.reset();
            shared.resets.fetch_add(1, Ordering::Relaxed);
            let mut queue = shared
                .queue
                .lock()
                .unwrap_or_else(|error| error.into_inner());
            queue.clear();
        }
        if shared.discontinuity.swap(false, Ordering::AcqRel) {
            processor.reset();
            shared
                .output
                .clear(shared.generation.load(Ordering::Acquire));
            shared.resets.fetch_add(1, Ordering::Relaxed);
        }

        let meta = {
            let mut queue = shared
                .queue
                .lock()
                .unwrap_or_else(|error| error.into_inner());
            queue.pop_into(&mut scratch)
        };
        if let Some(meta) = meta {
            if meta.generation == shared.generation.load(Ordering::Acquire)
                && meta.reset_epoch == shared.reset_epoch.load(Ordering::Acquire)
            {
                if processor.consume(&shared, meta, &scratch) {
                    last_pcm = Some(Instant::now());
                    stale_cleared = false;
                    stale_reset = false;
                } else {
                    shared.resets.fetch_add(1, Ordering::Relaxed);
                }
            }
            scratch.clear();
            continue;
        }

        if let Some(last_pcm_at) = last_pcm {
            let elapsed = last_pcm_at.elapsed();
            if !stale_cleared && elapsed >= Duration::from_millis(STALE_OUTPUT_MS) {
                shared
                    .output
                    .clear(shared.generation.load(Ordering::Acquire));
                stale_cleared = true;
            }
            if !stale_reset && elapsed >= Duration::from_millis(STALE_RESET_MS) {
                processor.reset();
                shared.resets.fetch_add(1, Ordering::Relaxed);
                stale_reset = true;
            }
        }
        thread::park_timeout(Duration::from_millis(WORKER_IDLE_POLL_MS));
    }
    shared
        .output
        .clear(shared.generation.load(Ordering::Acquire));
}

#[cfg(test)]
mod tests {
    use super::*;

    fn pcm16_stereo_tick_with_amp(freq: f32, tick: usize, amplitude: f32) -> Vec<u8> {
        let mut bytes = Vec::with_capacity(480 * 4);
        for frame in 0..480 {
            let sample_index = tick * 480 + frame;
            let time = sample_index as f32 / 48_000.0;
            let sample = (amplitude
                * (2.0 * std::f32::consts::PI * freq * time).sin()
                * i16::MAX as f32) as i16;
            bytes.extend_from_slice(&sample.to_le_bytes());
            bytes.extend_from_slice(&sample.to_le_bytes());
        }
        bytes
    }

    fn pcm16_stereo_tick(freq: f32, tick: usize) -> Vec<u8> {
        pcm16_stereo_tick_with_amp(freq, tick, 0.65)
    }

    fn wait_for(
        worker: &AudioHapticsWorker,
        generation: u64,
        timeout: Duration,
        predicate: impl Fn(OutputSnapshot) -> bool,
    ) -> OutputSnapshot {
        let start = Instant::now();
        loop {
            let output = worker.latest_output(generation);
            if predicate(output) || start.elapsed() >= timeout {
                return output;
            }
            thread::sleep(Duration::from_millis(2));
        }
    }

    #[test]
    fn bounded_queue_drops_oldest_complete_chunk() {
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        let mut queue = FixedPcmQueue::new();
        for value in 0_u8..12 {
            let data = vec![value; 480 * 4];
            let (frames, duration_us) = format.describe(data.len()).unwrap();
            let dropped = queue
                .push(
                    &data,
                    ChunkMeta {
                        generation: 1,
                        reset_epoch: 1,
                        format,
                        frames,
                        duration_us,
                    },
                )
                .unwrap();
            assert_eq!(dropped, value >= 10);
        }
        assert_eq!(queue.len, 10);
        assert_eq!(queue.queued_duration_us, 100_000);
        let mut scratch = Vec::with_capacity(QUEUE_SLOT_BYTES);
        queue.pop_into(&mut scratch).unwrap();
        assert_eq!(scratch[0], 2, "the first two complete chunks were dropped");
    }

    #[test]
    fn producer_returns_immediately_when_queue_lock_is_busy() {
        let worker = AudioHapticsWorker::new(7, 400);
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        let _guard = worker.shared.queue.lock().unwrap();
        let start = Instant::now();
        let result = worker.offer_pcm(7, format, &pcm16_stereo_tick(100.0, 0));
        assert_eq!(result, OfferResult::Busy);
        assert!(start.elapsed() < Duration::from_millis(20));
    }

    #[test]
    fn validation_rejects_stale_misaligned_and_oversized_chunks() {
        let worker = AudioHapticsWorker::new(3, 400);
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        assert_eq!(
            worker.offer_pcm(2, format, &pcm16_stereo_tick(100.0, 0)),
            OfferResult::StaleGeneration
        );
        assert_eq!(
            worker.offer_pcm(3, format, &[0, 1, 2]),
            OfferResult::Misaligned
        );
        let oversized = vec![0; QUEUE_SLOT_BYTES + 4];
        assert_eq!(
            worker.offer_pcm(3, format, &oversized),
            OfferResult::TooLarge
        );
    }

    #[test]
    fn xbox_pcm_calibration_suppresses_moderate_audio_but_keeps_strong_effects() {
        fn max_output(amplitude: f32, mask_threshold: u32) -> f32 {
            let generation = 31;
            let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
            let shared = Shared::new(generation, mask_threshold);
            let mut processor = Processor::new();
            let mut peak = 0.0_f32;
            for tick in 0..80 {
                let pcm = pcm16_stereo_tick_with_amp(100.0, tick, amplitude);
                let (frames, duration_us) = format.describe(pcm.len()).unwrap();
                assert!(processor.consume(
                    &shared,
                    ChunkMeta {
                        generation,
                        reset_epoch: 1,
                        format,
                        frames,
                        duration_us,
                    },
                    &pcm,
                ));
                let output = shared.output.load(generation);
                peak = peak.max(output.left).max(output.right);
            }
            peak
        }

        let quiet_default_peak = max_output(0.12, 500);
        let effect_default_peak = max_output(0.30, 500);
        let moderate_peak = max_output(0.12, 1200);
        let strong_peak = max_output(0.65, 1200);
        assert!(
            quiet_default_peak < 0.01,
            "low-level Xbox audio should stay below the default mask: {quiet_default_peak}"
        );
        assert!(
            effect_default_peak > 0.08,
            "clear effects must survive the default mask: {effect_default_peak}"
        );
        assert!(
            moderate_peak < 0.01,
            "moderate normalized Xbox audio should stay below the maximum mask: {moderate_peak}"
        );
        assert!(
            strong_peak > 0.20,
            "strong effects must survive Xbox PCM calibration: {strong_peak}"
        );
    }

    #[test]
    fn worker_decodes_pcm_and_stale_timeout_clears_output() {
        let generation = 9;
        let worker = AudioHapticsWorker::new(generation, 400);
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        for tick in 0..80 {
            let result = worker.offer_pcm(generation, format, &pcm16_stereo_tick(100.0, tick));
            assert!(matches!(
                result,
                OfferResult::Accepted | OfferResult::AcceptedDroppedOldest
            ));
            thread::sleep(Duration::from_millis(1));
        }
        let active = wait_for(&worker, generation, Duration::from_secs(1), |output| {
            output.left > 0.01 && output.left > output.right
        });
        assert!(
            active.left > active.right,
            "100 Hz must favor the low-frequency output"
        );
        let stale = wait_for(&worker, generation, Duration::from_millis(500), |output| {
            !output.is_active()
        });
        assert_eq!((stale.left, stale.right), (0.0, 0.0));
    }

    #[test]
    fn reset_rejects_old_generation_and_clears_output() {
        let worker = AudioHapticsWorker::new(11, 400);
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        for tick in 0..40 {
            let _ = worker.offer_pcm(11, format, &pcm16_stereo_tick(100.0, tick));
            thread::sleep(Duration::from_millis(1));
        }
        worker.reset(12);
        assert_eq!(
            worker.offer_pcm(11, format, &pcm16_stereo_tick(100.0, 41)),
            OfferResult::StaleGeneration
        );
        assert!(!worker.latest_output(12).is_active());
    }

    #[test]
    fn non_finite_float_pcm_fails_open_and_worker_recovers() {
        let generation = 13;
        let worker = AudioHapticsWorker::new(generation, 400);
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmF32Le).unwrap();
        let mut bytes = vec![0_u8; 480 * 8];
        bytes[0..4].copy_from_slice(&f32::NAN.to_le_bytes());
        assert_eq!(
            worker.offer_pcm(generation, format, &bytes),
            OfferResult::Accepted
        );
        thread::sleep(Duration::from_millis(30));
        assert!(!worker.latest_output(generation).is_active());

        let pcm16 = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        for tick in 0..50 {
            let _ = worker.offer_pcm(generation, pcm16, &pcm16_stereo_tick(100.0, tick));
            thread::sleep(Duration::from_millis(1));
        }
        let recovered = wait_for(&worker, generation, Duration::from_secs(1), |output| {
            output.left > 0.1
        });
        assert!(recovered.left > 0.1);
    }

    #[test]
    fn high_frequency_pcm_favors_high_frequency_output() {
        let generation = 14;
        let worker = AudioHapticsWorker::new(generation, 400);
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        for tick in 0..80 {
            let _ = worker.offer_pcm(generation, format, &pcm16_stereo_tick(3_000.0, tick));
            thread::sleep(Duration::from_millis(1));
        }
        let output = wait_for(&worker, generation, Duration::from_secs(1), |output| {
            output.right > 0.1 && output.right > output.left
        });
        assert!(
            output.right > output.left,
            "3 kHz must favor the high-frequency output"
        );
    }

    #[test]
    fn format_change_clears_previous_output_before_rebuilding() {
        let generation = 15;
        let worker = AudioHapticsWorker::new(generation, 400);
        let stereo = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        for tick in 0..50 {
            let _ = worker.offer_pcm(generation, stereo, &pcm16_stereo_tick(100.0, tick));
            thread::sleep(Duration::from_millis(1));
        }
        let active = wait_for(&worker, generation, Duration::from_secs(1), |output| {
            output.is_active()
        });
        assert!(active.is_active());

        let mono = PcmFormat::new(48_000, 1, PcmEncoding::PcmI16Le).unwrap();
        let silence = vec![0_u8; 480 * 2];
        assert_eq!(
            worker.offer_pcm(generation, mono, &silence),
            OfferResult::Accepted
        );
        let cleared = wait_for(&worker, generation, Duration::from_secs(1), |output| {
            output.sequence > active.sequence && !output.is_active()
        });
        assert!(!cleared.is_active());
    }

    #[test]
    fn malformed_direct_buffer_ranges_are_rejected() {
        assert_eq!(checked_buffer_range(64, 4, 8), Some(4..12));
        assert_eq!(checked_buffer_range(64, -1, 8), None);
        assert_eq!(checked_buffer_range(64, 0, -1), None);
        assert_eq!(checked_buffer_range(64, 60, 8), None);
        assert_eq!(checked_buffer_range(64, i64::MAX, i64::MAX), None);
    }

    #[test]
    fn mono_and_silence_pan_are_centered() {
        assert_eq!(stereo_pan(0.25, 0.25), (1.0, 1.0));
        assert_eq!(stereo_pan(0.0, 0.0), (1.0, 1.0));
    }

    #[test]
    fn worker_panic_is_contained_and_fails_open() {
        let generation = 16;
        let worker = AudioHapticsWorker::new(generation, 400);
        worker.panic_worker_for_test();
        let start = Instant::now();
        while worker.is_healthy() && start.elapsed() < Duration::from_secs(1) {
            thread::sleep(Duration::from_millis(2));
        }
        assert!(!worker.is_healthy());
        assert!(!worker.latest_output(generation).is_active());
        let format = PcmFormat::new(48_000, 2, PcmEncoding::PcmI16Le).unwrap();
        assert_eq!(
            worker.offer_pcm(generation, format, &pcm16_stereo_tick(100.0, 0)),
            OfferResult::Stopped
        );
    }

    #[test]
    fn workers_can_be_started_and_joined_repeatedly() {
        for generation in 20..40 {
            let worker = AudioHapticsWorker::new(generation, 400);
            assert!(worker.is_healthy());
            drop(worker);
        }
    }
}
