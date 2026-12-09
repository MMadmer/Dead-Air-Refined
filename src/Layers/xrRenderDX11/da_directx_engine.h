// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What the engine asks of the active renderer and the DirectX renderers answer through DirectX: the crash report's
// video memory figures (DXGI) and the loading screen's own presenter (Direct3D 11). They live in these modules, not in
// the engine's, so that a process on another graphics interface never names a DirectX module. Called when the module's
// mode is set up (SetupEnv).
void da_directx_engine_register();
