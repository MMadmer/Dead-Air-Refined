// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

class CUIWindow;

// What a window shows wrong as it stands: a text that is cut or has no string, a part that lies outside the screen, what can
// be chosen and has no size. A line for each, with the path of the part.
void AuditWindow(const CUIWindow& window, pcstr name, xr_vector<xr_string>& faults);

// Every screen of the table whose name has `mask` in it, each made, asked and thrown away. The number of screens.
size_t AuditScreens(pcstr mask, xr_vector<xr_string>& faults);
