// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The interface drawn into pictures for the loading screen's own presenter: CRender::RenderUIPicture.
#pragma once

namespace xray::render
{
// CRender::destroy: the targets go while the device is alive.
void da_ui_picture_destroy();
// Once a rendered frame: a while after the last picture its targets go.
void da_ui_picture_frame();
} // namespace xray::render
