#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A pipeline whose info the engine cannot give is that pipeline's loss, not a GPU restart. Run by android_port.py on
the reims-vgpu checkout.

The guest's driver asks about a new compute pipeline with an InfoIndirect command (thread counts, execution width).
Where the engine cannot build the pipeline, reims-vgpu faults the command, and the guest's IOGPUFamily restarts the GPU
for the process that asked. iPadOS 27 builds Apple's photo tone mapping (reintegrationLTCLTMKernelAll, an imageblock
kernel metal2vulkan has no translation for) as it starts, and whatever else that process had on the GPU went with it. Now
the refusal is logged, the reply stays as the guest prepared it, and the command completes. Work that then uses the
pipeline still faults, as before.

The edit must match exactly once, so a changed upstream stops the build.

usage: reims_info_lenient.py REIMS_VGPU_DIR"""
import pathlib
import sys

FILE = 'crates/reims-vgpu-core/src/gpu_task/exec.rs'
OLD = """                log::warn!("task {}: info faulted: {}", this.id(), exception(&t));
                reply.call(2);
                hold.land(t);
                return;
"""
NEW = """                // Henge (reims_info_lenient.py): answered with nothing, not a fault that restarts the GPU.
                log::warn!("task {}: info left unanswered: {}", this.id(), exception(&t));
                hold.land(t);
                signaled.store(fifo_event_value_in.wrapping_add(1), Ordering::SeqCst);
                let told = event
                    .as_ref()
                    .map_or(Ok(()), |e| e.set_signaled_value(signaled.load(Ordering::SeqCst)));
                if let Err(t) = told {
                    hold.land(t);
                    reply.call(2);
                    return;
                }
                reply.call(1);
                return;
"""

path = pathlib.Path(sys.argv[1]) / FILE
text = path.read_text()
if text.count(OLD) != 1:
    sys.exit(f'{FILE}: the info fault is not there once')
path.write_text(text.replace(OLD, NEW))
