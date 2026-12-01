//! Android-only JNI boundary for the renderer-independent audio haptics worker.

use std::collections::HashMap;
use std::slice;
use std::sync::atomic::{AtomicI64, Ordering};
use std::sync::{Arc, Mutex, OnceLock, TryLockError};

use jni::objects::{JByteBuffer, JClass};
use jni::sys::{jint, jlong};
use jni::JNIEnv;

use super::worker::checked_buffer_range;
use super::{legacy_threshold_to_mask, AudioHapticsWorker, OfferResult, PcmEncoding, PcmFormat};

static NEXT_HANDLE: AtomicI64 = AtomicI64::new(1);
static REGISTRY: OnceLock<Mutex<HashMap<i64, Arc<AudioHapticsWorker>>>> = OnceLock::new();

fn registry() -> &'static Mutex<HashMap<i64, Arc<AudioHapticsWorker>>> {
    REGISTRY.get_or_init(|| Mutex::new(HashMap::new()))
}

fn parse_generation(value: jlong) -> Option<u64> {
    u64::try_from(value).ok()
}

fn mask_threshold(legacy_threshold: jint) -> u32 {
    legacy_threshold_to_mask(legacy_threshold.max(0) as u32)
}

fn with_worker<R>(handle: jlong, f: impl FnOnce(&AudioHapticsWorker) -> R) -> Option<R> {
    let worker = {
        let guard = registry()
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        guard.get(&handle).cloned()
    }?;
    Some(f(&worker))
}

fn try_worker(handle: jlong) -> Result<Option<Arc<AudioHapticsWorker>>, ()> {
    match registry().try_lock() {
        Ok(guard) => Ok(guard.get(&handle).cloned()),
        Err(TryLockError::WouldBlock) => Err(()),
        Err(TryLockError::Poisoned(poisoned)) => Ok(poisoned.into_inner().get(&handle).cloned()),
    }
}

#[no_mangle]
pub extern "system" fn Java_com_xstreaming_audiohaptics_AudioHapticsBridge_nativeCreate(
    _env: JNIEnv<'_>,
    _class: JClass<'_>,
    generation: jlong,
    legacy_threshold: jint,
) -> jlong {
    let Some(generation) = parse_generation(generation) else {
        return 0;
    };
    let Ok(worker) = AudioHapticsWorker::try_new(generation, mask_threshold(legacy_threshold))
    else {
        return 0;
    };
    let handle = NEXT_HANDLE.fetch_add(1, Ordering::Relaxed);
    if handle <= 0 {
        return 0;
    }
    let mut guard = registry()
        .lock()
        .unwrap_or_else(|poisoned| poisoned.into_inner());
    guard.insert(handle, Arc::new(worker));
    handle
}

#[no_mangle]
pub extern "system" fn Java_com_xstreaming_audiohaptics_AudioHapticsBridge_nativeConfigure(
    _env: JNIEnv<'_>,
    _class: JClass<'_>,
    handle: jlong,
    generation: jlong,
    legacy_threshold: jint,
) {
    if let Some(generation) = parse_generation(generation) {
        let _ = with_worker(handle, |worker| {
            worker.configure(generation, mask_threshold(legacy_threshold));
        });
    }
}

#[no_mangle]
pub extern "system" fn Java_com_xstreaming_audiohaptics_AudioHapticsBridge_nativeOfferDirectPcm(
    env: JNIEnv<'_>,
    _class: JClass<'_>,
    handle: jlong,
    generation: jlong,
    buffer: JByteBuffer<'_>,
    offset: jint,
    length: jint,
    sample_rate: jint,
    channels: jint,
    encoding: jint,
) -> jint {
    let Some(generation) = parse_generation(generation) else {
        return OfferResult::StaleGeneration.code();
    };
    let Some(encoding) = PcmEncoding::from_code(encoding) else {
        return OfferResult::InvalidFormat.code();
    };
    let (Ok(sample_rate), Ok(channels)) = (u32::try_from(sample_rate), u16::try_from(channels))
    else {
        return OfferResult::InvalidFormat.code();
    };
    let Some(format) = PcmFormat::new(sample_rate, channels, encoding) else {
        return OfferResult::InvalidFormat.code();
    };
    let Ok(capacity) = env.get_direct_buffer_capacity(&buffer) else {
        return OfferResult::Misaligned.code();
    };
    let Some(range) = checked_buffer_range(capacity, i64::from(offset), i64::from(length)) else {
        return OfferResult::Misaligned.code();
    };
    let Ok(address) = env.get_direct_buffer_address(&buffer) else {
        return OfferResult::Misaligned.code();
    };
    // JNI guarantees a stable direct-buffer allocation for the duration of this call. The worker
    // copies this slice into its fixed queue before returning, so no Java memory is retained.
    let bytes = unsafe { slice::from_raw_parts(address.add(range.start), range.len()) };
    match try_worker(handle) {
        Ok(Some(worker)) => worker.offer_pcm(generation, format, bytes).code(),
        Ok(None) => OfferResult::Stopped.code(),
        Err(()) => OfferResult::Busy.code(),
    }
}

#[no_mangle]
pub extern "system" fn Java_com_xstreaming_audiohaptics_AudioHapticsBridge_nativePoll(
    _env: JNIEnv<'_>,
    _class: JClass<'_>,
    handle: jlong,
    generation: jlong,
) -> jlong {
    let Some(generation) = parse_generation(generation) else {
        return 0;
    };
    with_worker(handle, |worker| {
        worker.latest_output(generation).packed_levels() as jlong
    })
    .unwrap_or(0)
}

#[no_mangle]
pub extern "system" fn Java_com_xstreaming_audiohaptics_AudioHapticsBridge_nativeReset(
    _env: JNIEnv<'_>,
    _class: JClass<'_>,
    handle: jlong,
    generation: jlong,
) {
    if let Some(generation) = parse_generation(generation) {
        let _ = with_worker(handle, |worker| worker.reset(generation));
    }
}

#[no_mangle]
pub extern "system" fn Java_com_xstreaming_audiohaptics_AudioHapticsBridge_nativeDestroy(
    _env: JNIEnv<'_>,
    _class: JClass<'_>,
    handle: jlong,
) {
    let worker = {
        let mut guard = registry()
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        guard.remove(&handle)
    };
    // Joining can wait for the worker to observe shutdown, so never do it under the registry lock.
    drop(worker);
}
