//! The window on Android (Henge's port): none. The device is made with no window config, and Henge
//! draws the guest's scanout itself (rvg_graphics_device_read_display); this is the seam the shared
//! window code needs, answering that there is no window.

use std::sync::Arc;
use std::time::Duration;

use reims_vgpu_vulkan::core::platform::os::{Clock as _, MonoTime};
use reims_vgpu_vulkan::os::OsClock;

use crate::handle::Window;
use crate::screens::HostScreen;

/// A window's surface: nothing to draw into.
#[derive(Debug, Default)]
pub(crate) struct Surface;

impl Surface {
    pub(crate) fn new() -> Surface {
        Surface
    }

    pub(crate) fn request_draw(&self) {}

    pub(crate) fn request_cursor_draw(&self) {}

    pub(crate) fn set_refresh(&self, _refresh: Duration) {}

    pub(crate) fn close(&self) {}
}

/// A display made with a window config gets none on Android.
pub(crate) fn open(window: &Arc<Window>) {
    let _ = window;
    log::warn!("reims-vgpu-window: no windows on Android; Henge draws the scanout itself");
}

pub(crate) fn guest_mode_changed(_id: u64) {}

pub(crate) fn cursor_changed(_id: u64) {}

pub(crate) fn pointer_dropped(_id: u64, _at: (u16, u16), _mode: (u16, u16)) {}

pub(crate) fn close(_id: u64) {}

pub(crate) fn now() -> MonoTime {
    OsClock::new().now_mono()
}

pub(crate) fn host_screens() -> Vec<HostScreen> {
    Vec::new()
}
