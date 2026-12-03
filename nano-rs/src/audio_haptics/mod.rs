pub mod c_mode;
pub mod config;
pub mod dsp;
pub mod mapping;
pub mod smart;
pub mod worker;

pub use config::{dfo_r2_15_c1, legacy_threshold_to_mask, DFO_R2_15_C1, DFO_R2_15_COMMIT};
pub use dsp::{Analyzer, FrameOut};
pub use mapping::EngineParams;
pub use worker::{
    AudioHapticsWorker, OfferResult, OutputSnapshot, PcmEncoding, PcmFormat, WorkerStats,
};

#[cfg(target_os = "android")]
pub mod android;
