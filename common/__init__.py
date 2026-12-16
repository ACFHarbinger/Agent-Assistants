"""Code that more than one module needs: paths, the GPU lock and safe file writes.

Standard library only, and nothing here imports ``control``, ``pipeline``, ``harness`` or
``generation``. Import the modules by name with this app's root on ``sys.path`` (``from common import
gpu_lock``); a host repository adds that root itself, after its own. Loading a module by file
path would give it separate state.
"""
