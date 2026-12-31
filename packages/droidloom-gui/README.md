# droidloom-gui

Repackaged fork build of Droidloom's host management window (0.1.0-75) for
`[y900-local]`. The payload is built from `KIDult2226/droidloom`
`y900/rebase-v75` (`gui/`) with the GPUI dependencies pinned by
`gui/SOURCE_LOCK.json`, then hosted as a verified artifact on the private
`build-inputs` release; the GitHub-hosted builder only repacks it.

Includes the Vulkan ICD startup check: without a working GPU Vulkan ICD the
window exits with a clear error instead of silently falling back to GPUI's
broken OpenGL renderer. Runtime package metadata also lists the common Arch
Vulkan ICD packages as optional dependencies.
