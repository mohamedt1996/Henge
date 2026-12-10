// SPDX-License-Identifier: GPL-2.0-or-later
//! Henge's driver test of the new GPU runtime (android/gpu/newrt/README.md).
//!
//! `henge_m2v_probe(gipa, out, len)`: opens Vulkan, through the system's loader where `gipa` is NULL or through a
//! driver's own `vkGetInstanceProcAddr` (Turnip, opened by the app as Android opens a vendor driver), makes an
//! instance at the runtime's Vulkan version with no extensions, and checks each GPU against metal2vulkan-runtime's
//! floor (`floor::henge_check`, android/gpu/newrt/port.py). It writes a report of plain lines into `out` (NUL-ended,
//! cut at `len`) and answers 1 where a GPU meets the floor, 0 where none does, -1 where Vulkan did not open.
//!
//! The floor names `VK_KHR_surface` and `VK_KHR_swapchain`, a window's; the app has no window on the GPU's side
//! (it reads frames back), so the report lists them apart and a device that lacks only those passes.

use std::ffi::{c_char, c_void, CStr};
use std::fmt::Write as _;

use ash::vk;
use metal2vulkan_runtime::floor;

/// The extensions the runtime's floor names for a window, which Henge leaves out.
fn window_extension(name: &CStr) -> bool {
    name == ash::khr::surface::NAME || name == ash::khr::swapchain::NAME
}

fn version(v: u32) -> String {
    format!("{}.{}.{}", vk::api_version_major(v), vk::api_version_minor(v), vk::api_version_patch(v))
}

/// The report, and the answer.
///
/// # Safety
///
/// `gipa`, where given, is a loaded Vulkan driver's `vkGetInstanceProcAddr`.
unsafe fn probe(gipa: Option<vk::PFN_vkGetInstanceProcAddr>) -> (String, i32) {
    let mut r = String::new();
    let entry = match gipa {
        // SAFETY: by the caller.
        Some(gipa) => unsafe { ash::Entry::from_static_fn(ash::StaticFn { get_instance_proc_addr: gipa }) },
        // SAFETY: the system's loader, whose loading runs its initialisation alone.
        None => match unsafe { ash::Entry::load() } {
            Ok(entry) => entry,
            Err(e) => {
                let _ = writeln!(r, "the Vulkan loader did not load: {e}");
                return (r, -1);
            }
        },
    };
    // SAFETY: the entry is loaded.
    let instance_version = unsafe { entry.try_enumerate_instance_version() }.ok().flatten().unwrap_or(vk::API_VERSION_1_0);
    // SAFETY: as above.
    let instance_extensions = unsafe { entry.enumerate_instance_extension_properties(None) }.unwrap_or_default();
    let surface = instance_extensions
        .iter()
        .any(|p| p.extension_name_as_c_str().map(|n| n == ash::khr::surface::NAME).unwrap_or(false));
    let _ = writeln!(
        r,
        "instance: Vulkan {}, {} extensions{}",
        version(instance_version),
        instance_extensions.len(),
        if surface { "" } else { " (no VK_KHR_surface: no window from this driver, which Henge does not need)" }
    );
    let application = vk::ApplicationInfo::default().api_version(floor::VERSION);
    let info = vk::InstanceCreateInfo::default().application_info(&application);
    // SAFETY: `info` lives through the call.
    let instance = match unsafe { entry.create_instance(&info, None) } {
        Ok(instance) => instance,
        Err(e) => {
            let _ = writeln!(r, "vkCreateInstance at Vulkan {} refused: {e}", version(floor::VERSION));
            return (r, -1);
        }
    };
    // SAFETY: the instance lives.
    let physicals = unsafe { instance.enumerate_physical_devices() }.unwrap_or_default();
    if physicals.is_empty() {
        let _ = writeln!(r, "no GPU listed");
    }
    let mut answer = 0;
    for physical in physicals {
        // SAFETY: the instance listed it.
        let props = unsafe { instance.get_physical_device_properties(physical) };
        let mut driver = vk::PhysicalDeviceDriverProperties::default();
        let mut props2 = vk::PhysicalDeviceProperties2::default().push_next(&mut driver);
        // SAFETY: as above; Vulkan 1.2's structure on a 1.3 instance.
        unsafe { instance.get_physical_device_properties2(physical, &mut props2) };
        let name = props.device_name_as_c_str().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let driver_name = driver.driver_name_as_c_str().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let driver_info = driver.driver_info_as_c_str().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let _ = writeln!(
            r,
            "GPU: {name}, Vulkan {}, driver {driver_name} {driver_info} (version 0x{:x})",
            version(props.api_version),
            props.driver_version
        );
        // SAFETY: the instance was created at the floor's version and listed the device.
        match unsafe { floor::henge_check(&entry, &instance, physical) } {
            Ok(caps) => {
                answer = 1;
                let _ = writeln!(r, "  PASSES the new runtime's floor");
                let _ = writeln!(r, "  offers: {caps:?}");
            }
            Err(below) => {
                let (window, rest): (Vec<_>, Vec<_>) = below
                    .missing
                    .iter()
                    .partition(|m| matches!(m, floor::Missing::Extension(n) if window_extension(n)));
                if rest.is_empty() {
                    answer = 1;
                    let _ = writeln!(r, "  PASSES the new runtime's floor (without the window extensions, which Henge leaves out)");
                } else {
                    let _ = writeln!(r, "  BELOW the new runtime's floor: {} missing", rest.len());
                    for m in &rest {
                        let _ = writeln!(r, "  - {m}");
                    }
                }
                for m in &window {
                    let _ = writeln!(r, "  (window only, not needed: {m})");
                }
            }
        }
    }
    // SAFETY: nothing made from the instance lives.
    unsafe { instance.destroy_instance(None) };
    (r, answer)
}

/// See the module's documentation.
///
/// # Safety
///
/// `gipa` is NULL or a loaded Vulkan driver's `vkGetInstanceProcAddr`; `out` is writable for `len` bytes.
#[no_mangle]
pub unsafe extern "C" fn henge_m2v_probe(gipa: *const c_void, out: *mut c_char, len: usize) -> i32 {
    let gipa: Option<vk::PFN_vkGetInstanceProcAddr> =
        // SAFETY: a non-NULL `gipa` is the driver's entry point, by the caller.
        (!gipa.is_null()).then(|| unsafe { std::mem::transmute::<*const c_void, vk::PFN_vkGetInstanceProcAddr>(gipa) });
    // SAFETY: by the caller.
    let (report, answer) = match std::panic::catch_unwind(|| unsafe { probe(gipa) }) {
        Ok(done) => done,
        Err(e) => {
            let why = e
                .downcast_ref::<&str>()
                .map(|s| s.to_string())
                .or_else(|| e.downcast_ref::<String>().cloned())
                .unwrap_or_default();
            (format!("the check panicked: {why}\n"), -1)
        }
    };
    if !out.is_null() && len > 0 {
        let bytes = report.as_bytes();
        let n = bytes.len().min(len - 1);
        // SAFETY: `out` holds `len` bytes, by the caller.
        unsafe {
            std::ptr::copy_nonoverlapping(bytes.as_ptr(), out.cast::<u8>(), n);
            *out.add(n) = 0;
        }
    }
    answer
}

/// The metal2vulkan commit this library was built from (build.sh's pin).
#[no_mangle]
pub extern "C" fn henge_m2v_probe_rev() -> *const c_char {
    concat!(env!("HENGE_M2V_REV"), "\0").as_ptr().cast()
}
