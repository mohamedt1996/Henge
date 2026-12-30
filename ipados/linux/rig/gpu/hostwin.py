import sys,re,pathlib
r=pathlib.Path(sys.argv[1]); w=r/'crates/reims-vgpu-window'
for f in w.glob('src/**/*.rs'):
    t=f.read_text(); n=t.replace('target_os = "linux"','target_os = "none"').replace('target_os = "android"','target_os = "linux"')
    f.write_text(n)
c=w/'Cargo.toml'; t=c.read_text()
t=re.sub(r"\[target\.'cfg\(target_os = \"linux\"\)'\.dependencies\]\n.*?\n\n",'',t,flags=re.S).replace('target_os = "android"','target_os = "linux"')
c.write_text(t)
p=r/'crates/reims-vgpu-vulkan/src/platform.rs'; p.write_text(p.read_text().replace('#[cfg(not(target_os = "android"))]\n        crate::os::add_window','#[cfg(any())]\n        crate::os::add_window'))
# the rig's guest is arm64 (16 KiB pages) on an x86-64 host
for f in ('display/guest_display.rs','display/page.rs','guest/records.rs'):
    p=r/'crates/reims-vgpu-core/src'/f; p.write_text(p.read_text().replace('target_arch = "x86_64"','target_arch = "none"'))
