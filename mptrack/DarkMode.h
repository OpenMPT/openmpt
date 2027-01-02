/*
 * DarkMode.h
 * ----------
 * Purpose: Makes the user interface follow the dark app mode of Windows 10 / 11.
 * Notes  : GetSysColor() always returns the light palette unless a high-contrast theme is active, and
 *          there is no documented API for dark Win32 controls. Hence we have to combine three things:
 *          - the dark visual styles that are shipped with Windows (as used by e.g. Explorer),
 *          - custom painting of the few standard controls that do not have a (complete) dark visual style,
 *          - replacements for GetSysColor & co. that must be used by all of our own drawing code.
 *          Standard controls and dialogs are picked up automatically when they are created on the GUI thread,
 *          so there is no need to do anything special when adding a new dialog.
 * Authors: OpenMPT Devs
 * The OpenMPT source code is released under the BSD license. Read LICENSE for more details.
 */


#pragma once

#include "openmpt/all/BuildSettings.hpp"

OPENMPT_NAMESPACE_BEGIN

enum class DarkModePreference
{
	FollowSystem = 0,
	AlwaysLight,
	AlwaysDark,
};

namespace DarkMode
{
	// Determines if dark mode should be used with the given preference and the current system settings.
	// Always returns false on systems without dark mode support, and when using a high-contrast theme (as those come with their own system colors).
	bool ShouldUse(DarkModePreference preference);

	// Must be called on the GUI thread before the first window is created.
	void Initialize(DarkModePreference preference);
	// Re-evaluate system settings and update all existing windows if necessary. Returns true if the mode has changed.
	bool Update(DarkModePreference preference);

	// Is dark mode currently in use?
	bool IsActive();

	// Drop-in replacements for the Win32 functions of the same name, returning dark colors if dark mode is active.
	COLORREF GetSysColor(int index);
	HBRUSH GetSysColorBrush(int index);
	BOOL DrawEdge(HDC hdc, RECT *rect, UINT edge, UINT flags);

	// Do not touch any child windows that are going to be created inside this window (for third-party plugin editors).
	void ExcludeChildren(HWND hwnd);
	// This control chooses its own colors in response to WM_CTLCOLOR messages.
	void KeepCustomColors(HWND hwnd);

	// CCheckListBox always paints its items using the light system colors.
	class CheckListBox : public CCheckListBox
	{
	public:
		void DrawItem(DRAWITEMSTRUCT *drawItem) override;
	};

	// The old-style common dialogs (e.g. color and font picker) do not support dark mode on their own, unlike the file dialogs.
	// They are only themed while an instance of this class exists.
	class CommonDialogScope
	{
	public:
		CommonDialogScope();
		~CommonDialogScope();
		CommonDialogScope(const CommonDialogScope &) = delete;
		CommonDialogScope &operator=(const CommonDialogScope &) = delete;
	};
}

OPENMPT_NAMESPACE_END
