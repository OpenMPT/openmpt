/*
 * DarkMode.cpp
 * ------------
 * Purpose: Makes the user interface follow the dark app mode of Windows 10 / 11.
 * Notes  : See DarkMode.h for an overview.
 * Authors: OpenMPT Devs
 * The OpenMPT source code is released under the BSD license. Read LICENSE for more details.
 */


#include "stdafx.h"
#include "DarkMode.h"
#include "HighDPISupport.h"
#include "MPTrackUtil.h"
#include "mpt/osinfo/windows_version.hpp"

#include <array>
#include <map>
#include <set>
#include <string>

#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>


OPENMPT_NAMESPACE_BEGIN


namespace DarkMode
{


#ifndef BST_HOT
#define BST_HOT 0x0200
#endif

// Undocumented messages for drawing themed menu bars
static constexpr UINT WM_UAHDRAWMENU = 0x0091;
static constexpr UINT WM_UAHDRAWMENUITEM = 0x0092;
// Undocumented messages for drawing themed window frames
static constexpr UINT WM_NCUAHDRAWCAPTION = 0x00AE;
static constexpr UINT WM_NCUAHDRAWFRAME = 0x00AF;

struct UAHMENU
{
	HMENU hmenu;
	HDC hdc;
	DWORD dwFlags;
};

struct UAHDRAWMENUITEM
{
	DRAWITEMSTRUCT dis;
	UAHMENU um;
	int iPosition;
	// More fields follow
};


enum class ControlType : DWORD_PTR
{
	None,  // Not a window we care about
	Window,
	Dialog,
	MessageBox,
	MDIClient,
	Button,
	ComboBox,
	Edit,
	Header,
	Link,
	ListBox,
	ListView,
	Progress,
	ScrollBar,
	Static,
	StatusBar,
	Tab,
	Toolbar,
	Tooltip,
	TrackBar,
	TreeView,
	UpDown,
};


static constexpr COLORREF Gray(uint8 c) { return RGB(c, c, c); }

static constexpr COLORREF ColorFace = Gray(0x20);
static constexpr COLORREF ColorWindow = Gray(0x2B);
static constexpr COLORREF ColorText = Gray(0xF0);
static constexpr COLORREF ColorGrayText = Gray(0x8A);
static constexpr COLORREF ColorEdgeLight = Gray(0x4C);
static constexpr COLORREF ColorEdgeDark = Gray(0x0C);
static constexpr COLORREF ColorBorder = Gray(0x5A);
static constexpr COLORREF ColorHot = Gray(0x3A);
static constexpr COLORREF ColorPressed = Gray(0x4A);
static constexpr COLORREF ColorWorkspace = Gray(0x18);

static constexpr UINT_PTR SubclassID = 0x4D505444;
static constexpr TCHAR CustomColorsProp[] = _T("OpenMPT.CustomColors");

static bool g_active = false;
static HHOOK g_hook = nullptr;
static int g_commonDialogs = 0;
static std::set<HWND> g_windows;
static std::map<ATOM, HBRUSH> g_originalClassBrushes;


/////////////////////////////////////////////////////////////////////////////
// System interface

struct SystemFunctions
{
	using PSetPreferredAppMode = int(WINAPI *)(int);
	using PAllowDarkModeForWindow = BOOL(WINAPI *)(HWND, BOOL);
	using PFlushMenuThemes = void(WINAPI *)();
	using PDwmSetWindowAttribute = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);

	PSetPreferredAppMode SetPreferredAppMode = nullptr;
	PAllowDarkModeForWindow AllowDarkModeForWindow = nullptr;
	PFlushMenuThemes FlushMenuThemes = nullptr;
	PDwmSetWindowAttribute DwmSetWindowAttribute = nullptr;
	bool supported = false;

	SystemFunctions()
	{
		// Dark mode for desktop applications was introduced in Windows 10 1809.
		const auto version = mpt::osinfo::windows::Version::Current();
		if(mpt::OS::Windows::IsWine() || !version.IsAtLeast(mpt::osinfo::windows::Version::Win10) || version.GetBuild() < 17763)
			return;

		HMODULE uxtheme = ::GetModuleHandle(_T("uxtheme.dll"));
		if(!uxtheme)
			return;
		// These functions are only exported by ordinal. In Windows 10 1809, ordinal 135 is AllowDarkModeForApp(BOOL), which does what we want when passing 1.
		SetPreferredAppMode = reinterpret_cast<PSetPreferredAppMode>(::GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
		AllowDarkModeForWindow = reinterpret_cast<PAllowDarkModeForWindow>(::GetProcAddress(uxtheme, MAKEINTRESOURCEA(133)));
		FlushMenuThemes = reinterpret_cast<PFlushMenuThemes>(::GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));

		mpt::PathString systemPath = mpt::common_directories::get_system_directory();
		if(HMODULE dwmapi = ::LoadLibrary((systemPath + P_("dwmapi.dll")).AsNative().c_str()))
			DwmSetWindowAttribute = reinterpret_cast<PDwmSetWindowAttribute>(::GetProcAddress(dwmapi, "DwmSetWindowAttribute"));

		supported = SetPreferredAppMode && AllowDarkModeForWindow && FlushMenuThemes;
	}

	static const SystemFunctions &Get()
	{
		static const SystemFunctions instance;
		return instance;
	}
};


static bool IsHighContrast()
{
	HIGHCONTRAST hc{};
	hc.cbSize = sizeof(hc);
	return ::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}


static bool IsSystemDark()
{
	bool dark = false;
	HKEY key = nullptr;
	if(::RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"), 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
	{
		DWORD value = 1, size = sizeof(value), type = REG_DWORD;
		if(::RegQueryValueEx(key, _T("AppsUseLightTheme"), nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) == ERROR_SUCCESS && type == REG_DWORD)
			dark = (value == 0);
		::RegCloseKey(key);
	}
	return dark;
}


bool ShouldUse(DarkModePreference preference)
{
	if(preference == DarkModePreference::AlwaysLight || !SystemFunctions::Get().supported || IsHighContrast())
		return false;
	return preference == DarkModePreference::AlwaysDark || IsSystemDark();
}


bool IsActive()
{
	return g_active;
}


/////////////////////////////////////////////////////////////////////////////
// Replacements for Win32 functions

COLORREF GetSysColor(int index)
{
	if(!g_active)
		return ::GetSysColor(index);

	switch(index)
	{
	case COLOR_BTNFACE:
	case COLOR_MENU:
	case COLOR_MENUBAR:
	case COLOR_SCROLLBAR:
	case COLOR_ACTIVEBORDER:
	case COLOR_INACTIVEBORDER:
		return ColorFace;
	case COLOR_WINDOW:
	case COLOR_INFOBK:
		return ColorWindow;
	case COLOR_BTNTEXT:
	case COLOR_WINDOWTEXT:
	case COLOR_MENUTEXT:
	case COLOR_INFOTEXT:
	case COLOR_CAPTIONTEXT:
		return ColorText;
	case COLOR_GRAYTEXT:
	case COLOR_INACTIVECAPTIONTEXT:
		return ColorGrayText;
	case COLOR_BTNHIGHLIGHT:
	case COLOR_3DLIGHT:
		return ColorEdgeLight;
	case COLOR_BTNSHADOW:
	case COLOR_3DDKSHADOW:
		return ColorEdgeDark;
	case COLOR_WINDOWFRAME:
		return ColorBorder;
	case COLOR_APPWORKSPACE:
		return ColorWorkspace;
	case COLOR_HOTLIGHT:
		return RGB(0x60, 0xB0, 0xFF);
	default:
		// The remaining colors (most importantly the selection colors) work just as well in dark mode.
		return ::GetSysColor(index);
	}
}


HBRUSH GetSysColorBrush(int index)
{
	if(!g_active)
		return ::GetSysColorBrush(index);

	// Like the real system color brushes, these are never deleted.
	static std::map<COLORREF, HBRUSH> brushes;
	HBRUSH &brush = brushes[GetSysColor(index)];
	if(!brush)
		brush = ::CreateSolidBrush(GetSysColor(index));
	return brush;
}


static void FillRectColor(HDC hdc, const RECT &rect, COLORREF color)
{
	const COLORREF oldColor = ::SetDCBrushColor(hdc, color);
	::FillRect(hdc, &rect, GetStockBrush(DC_BRUSH));
	::SetDCBrushColor(hdc, oldColor);
}


static void FrameRectColor(HDC hdc, const RECT &rect, COLORREF color)
{
	const COLORREF oldColor = ::SetDCBrushColor(hdc, color);
	::FrameRect(hdc, &rect, GetStockBrush(DC_BRUSH));
	::SetDCBrushColor(hdc, oldColor);
}


BOOL DrawEdge(HDC hdc, RECT *rect, UINT edge, UINT flags)
{
	if(!g_active)
		return ::DrawEdge(hdc, rect, edge, flags);

	RECT rc = *rect;
	const std::array<std::pair<UINT, UINT>, 2> borders = {{{BDR_RAISEDOUTER, BDR_SUNKENOUTER}, {BDR_RAISEDINNER, BDR_SUNKENINNER}}};
	for(const auto &[raised, sunken] : borders)
	{
		if(!(edge & (raised | sunken)))
			continue;
		const COLORREF topLeft = (edge & raised) ? ColorEdgeLight : ColorEdgeDark;
		const COLORREF bottomRight = (edge & raised) ? ColorEdgeDark : ColorEdgeLight;
		if(flags & BF_LEFT)
			FillRectColor(hdc, {rc.left, rc.top, rc.left + 1, rc.bottom}, topLeft);
		if(flags & BF_TOP)
			FillRectColor(hdc, {rc.left, rc.top, rc.right, rc.top + 1}, topLeft);
		if(flags & BF_RIGHT)
			FillRectColor(hdc, {rc.right - 1, rc.top, rc.right, rc.bottom}, bottomRight);
		if(flags & BF_BOTTOM)
			FillRectColor(hdc, {rc.left, rc.bottom - 1, rc.right, rc.bottom}, bottomRight);
		if(flags & BF_LEFT)
			rc.left++;
		if(flags & BF_TOP)
			rc.top++;
		if(flags & BF_RIGHT)
			rc.right--;
		if(flags & BF_BOTTOM)
			rc.bottom--;
	}
	if(flags & BF_MIDDLE)
		FillRectColor(hdc, rc, ColorFace);
	if(flags & BF_ADJUST)
		*rect = rc;
	return TRUE;
}


/////////////////////////////////////////////////////////////////////////////
// Helpers

static std::wstring GetText(HWND hwnd)
{
	std::wstring text(::GetWindowTextLengthW(hwnd) + 1, L'\0');
	text.resize(::GetWindowTextW(hwnd, text.data(), static_cast<int>(text.size())));
	return text;
}


static HFONT GetFont(HWND hwnd)
{
	const auto font = reinterpret_cast<HFONT>(::SendMessage(hwnd, WM_GETFONT, 0, 0));
	return font ? font : GetStockFont(DEFAULT_GUI_FONT);
}


// Paints a control in response to WM_PAINT / WM_PRINTCLIENT
template <typename TPaintFunc>
static void PaintControl(HWND hwnd, WPARAM printDC, bool buffered, TPaintFunc paint)
{
	PAINTSTRUCT ps{};
	HDC hdc = printDC ? reinterpret_cast<HDC>(printDC) : ::BeginPaint(hwnd, &ps);
	CRect rect;
	::GetClientRect(hwnd, &rect);

	HDC memDC = nullptr;
	HBITMAP bitmap = nullptr;
	if(buffered && !rect.IsRectEmpty())
	{
		memDC = ::CreateCompatibleDC(hdc);
		bitmap = ::CreateCompatibleBitmap(hdc, rect.Width(), rect.Height());
	}
	if(memDC && bitmap)
	{
		const auto oldBitmap = SelectBitmap(memDC, bitmap);
		const auto oldFont = SelectFont(memDC, GetFont(hwnd));
		FillRectColor(memDC, rect, ColorFace);
		paint(memDC, rect);
		::BitBlt(hdc, 0, 0, rect.Width(), rect.Height(), memDC, 0, 0, SRCCOPY);
		SelectFont(memDC, oldFont);
		SelectBitmap(memDC, oldBitmap);
	} else
	{
		const auto oldFont = SelectFont(hdc, GetFont(hwnd));
		paint(hdc, rect);
		SelectFont(hdc, oldFont);
	}
	if(bitmap)
		DeleteBitmap(bitmap);
	if(memDC)
		::DeleteDC(memDC);

	if(!printDC)
		::EndPaint(hwnd, &ps);
}


/////////////////////////////////////////////////////////////////////////////
// Custom painting of standard controls

static bool IsCheckBoxOrRadioButton(DWORD style)
{
	if(style & BS_PUSHLIKE)
		return false;
	switch(style & BS_TYPEMASK)
	{
	case BS_CHECKBOX:
	case BS_AUTOCHECKBOX:
	case BS_3STATE:
	case BS_AUTO3STATE:
	case BS_RADIOBUTTON:
	case BS_AUTORADIOBUTTON:
		return true;
	}
	return false;
}


// The dark visual styles have dark check marks, but the text is still black.
static void PaintCheckBox(HWND hwnd, HDC hdc, CRect rect)
{
	const DWORD style = ::GetWindowLong(hwnd, GWL_STYLE);
	const DWORD type = style & BS_TYPEMASK;
	const bool isRadio = (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON);
	const LRESULT state = ::SendMessage(hwnd, BM_GETSTATE, 0, 0);
	const LRESULT uiState = ::SendMessage(hwnd, WM_QUERYUISTATE, 0, 0);
	const bool enabled = ::IsWindowEnabled(hwnd) != FALSE;

	// Radio button states have the same layout as the first eight check box states
	int themeState = CBS_UNCHECKEDNORMAL;
	if((state & 3) == BST_CHECKED)
		themeState = CBS_CHECKEDNORMAL;
	else if((state & 3) == BST_INDETERMINATE)
		themeState = CBS_MIXEDNORMAL;
	if(!enabled)
		themeState += CBS_UNCHECKEDDISABLED - CBS_UNCHECKEDNORMAL;
	else if(state & BST_PUSHED)
		themeState += CBS_UNCHECKEDPRESSED - CBS_UNCHECKEDNORMAL;
	else if(state & BST_HOT)
		themeState += CBS_UNCHECKEDHOT - CBS_UNCHECKEDNORMAL;

	const int part = isRadio ? BP_RADIOBUTTON : BP_CHECKBOX;
	const int defaultSize = HighDPISupport::ScalePixels(13, hwnd);
	SIZE glyphSize{defaultSize, defaultSize};
	HTHEME theme = ::OpenThemeData(hwnd, L"Button");
	if(theme)
		::GetThemePartSize(theme, hdc, part, themeState, nullptr, TS_DRAW, &glyphSize);

	const bool multiLine = (style & BS_MULTILINE) != 0;
	const std::wstring text = GetText(hwnd);
	UINT format = DT_LEFT | (multiLine ? DT_WORDBREAK : DT_SINGLELINE);
	if(uiState & UISF_HIDEACCEL)
		format |= DT_HIDEPREFIX;

	CRect glyphRect = rect, textRect = rect;
	const int spacing = HighDPISupport::ScalePixels(3, hwnd);
	if(style & BS_LEFTTEXT)
	{
		glyphRect.left = glyphRect.right - glyphSize.cx;
		textRect.right = glyphRect.left - spacing;
	} else
	{
		glyphRect.right = glyphRect.left + glyphSize.cx;
		textRect.left = glyphRect.right + spacing;
	}

	CRect measuredRect{0, 0, textRect.Width(), 0};
	::DrawTextW(hdc, text.c_str(), -1, &measuredRect, format | DT_CALCRECT);
	const DWORD verticalAlign = (style & BS_VCENTER);
	if(verticalAlign == BS_BOTTOM)
		textRect.top = textRect.bottom - measuredRect.Height();
	else if(verticalAlign != BS_TOP)
		textRect.top += (textRect.Height() - measuredRect.Height()) / 2;
	textRect.bottom = textRect.top + measuredRect.Height();
	const DWORD horizontalAlign = (style & BS_CENTER);
	if(horizontalAlign == BS_RIGHT)
		textRect.left = std::max(textRect.left, textRect.right - measuredRect.Width());
	else if(horizontalAlign == BS_CENTER)
		textRect.left += std::max(0, (textRect.Width() - measuredRect.Width()) / 2);
	textRect.right = std::min(textRect.right, textRect.left + measuredRect.Width());

	if(verticalAlign == BS_TOP)
		glyphRect.bottom = glyphRect.top + glyphSize.cy;
	else if(verticalAlign == BS_BOTTOM)
		glyphRect.top = glyphRect.bottom - glyphSize.cy;
	else
		glyphRect.top += (glyphRect.Height() - glyphSize.cy) / 2;
	glyphRect.bottom = glyphRect.top + glyphSize.cy;

	if(theme)
	{
		::DrawThemeBackground(theme, hdc, part, themeState, &glyphRect, nullptr);
		::CloseThemeData(theme);
	} else
	{
		UINT frameState = isRadio ? DFCS_BUTTONRADIO : DFCS_BUTTONCHECK;
		if(state & 3)
			frameState |= DFCS_CHECKED;
		if(!enabled)
			frameState |= DFCS_INACTIVE;
		::DrawFrameControl(hdc, &glyphRect, DFC_BUTTON, frameState);
	}

	::SetBkMode(hdc, TRANSPARENT);
	::SetTextColor(hdc, enabled ? ColorText : ColorGrayText);
	::DrawTextW(hdc, text.c_str(), -1, &textRect, format);

	if((state & BST_FOCUS) && !(uiState & UISF_HIDEFOCUS) && !text.empty())
	{
		textRect.InflateRect(1, 1);
		textRect.IntersectRect(textRect, rect);
		::SetTextColor(hdc, ColorText);
		::SetBkColor(hdc, ColorFace);
		::DrawFocusRect(hdc, &textRect);
	}
}


static void PaintGroupBox(HWND hwnd, HDC hdc, CRect rect)
{
	const DWORD style = ::GetWindowLong(hwnd, GWL_STYLE);
	const LRESULT uiState = ::SendMessage(hwnd, WM_QUERYUISTATE, 0, 0);
	const std::wstring text = GetText(hwnd);
	const UINT format = DT_SINGLELINE | ((uiState & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0);

	CRect textRect;
	::DrawTextW(hdc, text.empty() ? L"X" : text.c_str(), -1, &textRect, format | DT_CALCRECT);
	const int margin = HighDPISupport::ScalePixels(9, hwnd), padding = HighDPISupport::ScalePixels(2, hwnd);
	if((style & BS_CENTER) == BS_CENTER)
		textRect.OffsetRect((rect.Width() - textRect.Width()) / 2, 0);
	else if(style & BS_RIGHT)
		textRect.OffsetRect(rect.right - margin - textRect.Width(), 0);
	else
		textRect.OffsetRect(margin, 0);

	const int savedDC = ::SaveDC(hdc);
	if(!text.empty())
	{
		CRect background = textRect;
		background.InflateRect(padding, 0);
		FillRectColor(hdc, background, ColorFace);
		::SetBkMode(hdc, TRANSPARENT);
		::SetTextColor(hdc, ::IsWindowEnabled(hwnd) ? ColorText : ColorGrayText);
		::DrawTextW(hdc, text.c_str(), -1, &textRect, format);
		::ExcludeClipRect(hdc, background.left, background.top, background.right, background.bottom);
	}
	rect.top += textRect.Height() / 2;
	FrameRectColor(hdc, rect, ColorEdgeLight);
	::RestoreDC(hdc, savedDC);
}


static bool IsEtchedLine(DWORD style)
{
	const DWORD type = style & SS_TYPEMASK;
	return type == SS_ETCHEDHORZ || type == SS_ETCHEDVERT || type == SS_ETCHEDFRAME;
}


static bool IsPlainText(DWORD style)
{
	const DWORD type = style & SS_TYPEMASK;
	return type == SS_LEFT || type == SS_CENTER || type == SS_RIGHT || type == SS_SIMPLE || type == SS_LEFTNOWORDWRAP;
}


static void PaintEtchedLine(HWND hwnd, HDC hdc, CRect rect)
{
	switch(::GetWindowLong(hwnd, GWL_STYLE) & SS_TYPEMASK)
	{
	case SS_ETCHEDHORZ:
		rect.bottom = rect.top + 1;
		break;
	case SS_ETCHEDVERT:
		rect.right = rect.left + 1;
		break;
	}
	FrameRectColor(hdc, rect, ColorEdgeLight);
}


// Text color of disabled static controls cannot be influenced by the parent window
static void PaintDisabledText(HWND hwnd, HDC hdc, CRect rect)
{
	const DWORD style = ::GetWindowLong(hwnd, GWL_STYLE);
	const DWORD type = style & SS_TYPEMASK;
	UINT format = DT_EXPANDTABS;
	if(type == SS_CENTER)
		format |= DT_CENTER;
	else if(type == SS_RIGHT)
		format |= DT_RIGHT;
	if(style & SS_CENTERIMAGE)
		format |= DT_SINGLELINE | DT_VCENTER;
	else if(type == SS_SIMPLE)
		format |= DT_SINGLELINE;
	else if(type != SS_LEFTNOWORDWRAP)
		format |= DT_WORDBREAK;
	if(style & SS_NOPREFIX)
		format |= DT_NOPREFIX;
	else if(::SendMessage(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL)
		format |= DT_HIDEPREFIX;
	switch(style & SS_ELLIPSISMASK)
	{
	case SS_ENDELLIPSIS: format |= DT_END_ELLIPSIS | DT_SINGLELINE; break;
	case SS_PATHELLIPSIS: format |= DT_PATH_ELLIPSIS | DT_SINGLELINE; break;
	case SS_WORDELLIPSIS: format |= DT_WORD_ELLIPSIS | DT_SINGLELINE; break;
	}
	::SetBkMode(hdc, TRANSPARENT);
	::SetTextColor(hdc, ColorGrayText);
	::DrawTextW(hdc, GetText(hwnd).c_str(), -1, &rect, format);
}


static void PaintTabControl(HWND hwnd, HDC hdc, CRect rect)
{
	const DWORD style = ::GetWindowLong(hwnd, GWL_STYLE);
	const int numItems = TabCtrl_GetItemCount(hwnd), selected = TabCtrl_GetCurSel(hwnd);
	const HIMAGELIST images = TabCtrl_GetImageList(hwnd);

	TCHITTESTINFO hitTest{};
	::GetCursorPos(&hitTest.pt);
	const bool cursorInside = (::WindowFromPoint(hitTest.pt) == hwnd);
	::ScreenToClient(hwnd, &hitTest.pt);
	const int hotItem = cursorInside ? TabCtrl_HitTest(hwnd, &hitTest) : -1;

	if(!(style & (TCS_BUTTONS | TCS_VERTICAL)))
	{
		CRect pane = rect;
		TabCtrl_AdjustRect(hwnd, FALSE, &pane);
		CRect frame = rect;
		if(style & TCS_BOTTOM)
			frame.bottom = std::min(frame.bottom, pane.bottom + 3);
		else
			frame.top = std::max(frame.top, pane.top - 3);
		if(frame.top < frame.bottom)
			FrameRectColor(hdc, frame, ColorEdgeLight);
	}

	const auto drawItem = [&](const int item)
	{
		CRect itemRect;
		if(!TabCtrl_GetItemRect(hwnd, item, &itemRect))
			return;
		std::array<wchar_t, 256> text{};
		TCITEMW info{};
		info.mask = TCIF_TEXT | TCIF_IMAGE;
		info.pszText = text.data();
		info.cchTextMax = static_cast<int>(text.size());
		::SendMessage(hwnd, TCM_GETITEMW, item, reinterpret_cast<LPARAM>(&info));

		const bool isSelected = (item == selected);
		if(isSelected && !(style & TCS_BUTTONS))
			itemRect.InflateRect(2, 2, 2, 1);
		FillRectColor(hdc, itemRect, isSelected ? ColorHot : ((item == hotItem) ? ColorWindow : ColorFace));
		FrameRectColor(hdc, itemRect, ColorEdgeLight);
		if(isSelected && !(style & (TCS_BUTTONS | TCS_BOTTOM)))
			FillRectColor(hdc, {itemRect.left, itemRect.top, itemRect.right, itemRect.top + HighDPISupport::ScalePixels(2, hwnd)}, ::GetSysColor(COLOR_HIGHLIGHT));

		int imageWidth = 0, imageHeight = 0;
		const int spacing = HighDPISupport::ScalePixels(4, hwnd);
		const bool hasImage = images && info.iImage >= 0 && ::ImageList_GetIconSize(images, &imageWidth, &imageHeight);
		CRect textRect;
		::DrawTextW(hdc, info.pszText, -1, &textRect, DT_SINGLELINE | DT_CALCRECT);
		int contentWidth = textRect.Width() + (hasImage ? (imageWidth + spacing) : 0);
		CRect content = itemRect;
		content.left += std::max(0, (itemRect.Width() - contentWidth) / 2);
		if(hasImage)
		{
			::ImageList_Draw(images, info.iImage, hdc, content.left, content.top + (content.Height() - imageHeight) / 2, ILD_TRANSPARENT);
			content.left += imageWidth + spacing;
		}
		::SetBkMode(hdc, TRANSPARENT);
		::SetTextColor(hdc, ::IsWindowEnabled(hwnd) ? ColorText : ColorGrayText);
		::DrawTextW(hdc, info.pszText, -1, &content, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

		if(isSelected && ::GetFocus() == hwnd && !(::SendMessage(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
		{
			itemRect.DeflateRect(3, 3);
			::SetBkColor(hdc, ColorFace);
			::DrawFocusRect(hdc, &itemRect);
		}
	};
	for(int item = 0; item < numItems; item++)
	{
		if(item != selected)
			drawItem(item);
	}
	// Selected item is slightly larger than the others and thus must be painted last
	if(selected >= 0)
		drawItem(selected);
}


static void PaintStatusBar(HWND hwnd, HDC hdc, CRect rect)
{
	const int numParts = static_cast<int>(::SendMessage(hwnd, SB_GETPARTS, 0, 0));
	const int padding = HighDPISupport::ScalePixels(3, hwnd);
	FillRectColor(hdc, {rect.left, rect.top, rect.right, rect.top + 1}, ColorEdgeLight);
	::SetBkMode(hdc, TRANSPARENT);
	::SetTextColor(hdc, ColorText);
	for(int part = 0; part < numParts; part++)
	{
		CRect partRect;
		if(!::SendMessage(hwnd, SB_GETRECT, part, reinterpret_cast<LPARAM>(&partRect)))
			continue;
		if(part < numParts - 1)
			FillRectColor(hdc, {partRect.right, partRect.top, partRect.right + 1, partRect.bottom}, ColorEdgeLight);
		const LRESULT length = ::SendMessage(hwnd, SB_GETTEXTLENGTHW, part, 0);
		if(HIWORD(length) & SBT_OWNERDRAW)
			continue;
		std::wstring text(LOWORD(length) + 1, L'\0');
		::SendMessage(hwnd, SB_GETTEXTW, part, reinterpret_cast<LPARAM>(text.data()));
		partRect.DeflateRect(padding, 0);
		::DrawTextW(hdc, text.c_str(), -1, &partRect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
	}
}


// MFC paints the background of its control bars and docking areas using the light ReBar visual style
static bool IsMFCControlBar(HWND hwnd)
{
	std::array<wchar_t, 16> name{};
	::GetClassNameW(hwnd, name.data(), static_cast<int>(name.size()));
	return std::wstring_view{name.data()}.substr(0, 13) == L"AfxControlBar";
}


static void FillBackground(HDC hdc)
{
	// The device context may be the one of the entire window or just the client area
	RECT rect;
	if(::GetClipBox(hdc, &rect) != ERROR)
		FillRectColor(hdc, rect, ColorFace);
}


static void PaintNonClientBackground(HWND hwnd)
{
	CRect windowRect, clientRect;
	::GetWindowRect(hwnd, &windowRect);
	::GetClientRect(hwnd, &clientRect);
	::MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT *>(&clientRect), 2);
	clientRect.OffsetRect(-windowRect.TopLeft());
	windowRect.OffsetRect(-windowRect.TopLeft());
	HDC hdc = ::GetWindowDC(hwnd);
	::ExcludeClipRect(hdc, clientRect.left, clientRect.top, clientRect.right, clientRect.bottom);
	FillRectColor(hdc, windowRect, ColorFace);
	::ReleaseDC(hwnd, hdc);
}


static bool IsMDIChildFrame(HWND hwnd)
{
	return (::GetWindowLong(hwnd, GWL_EXSTYLE) & WS_EX_MDICHILD) && (::GetWindowLong(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION && !::IsZoomed(hwnd);
}


// Windows always uses the light visual style for the frames of MDI child windows
static void PaintMDIChildFrame(HWND hwnd, bool active)
{
	if(!::IsWindowVisible(hwnd))
		return;
	CRect windowRect, clientRect;
	::GetWindowRect(hwnd, &windowRect);
	::GetClientRect(hwnd, &clientRect);
	::MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT *>(&clientRect), 2);
	const CPoint origin = windowRect.TopLeft();
	clientRect.OffsetRect(-origin);
	windowRect.OffsetRect(-origin);

	TITLEBARINFOEX info{};
	info.cbSize = sizeof(info);
	::SendMessage(hwnd, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
	CRect titleRect = info.rcTitleBar;
	titleRect.OffsetRect(-origin);

	HDC hdc = ::GetWindowDC(hwnd);
	if(!::IsIconic(hwnd))
		::ExcludeClipRect(hdc, clientRect.left, clientRect.top, clientRect.right, clientRect.bottom);
	const COLORREF background = active ? ColorHot : ColorFace;
	FillRectColor(hdc, windowRect, background);
	FrameRectColor(hdc, windowRect, active ? ColorBorder : ColorEdgeLight);
	::SetBkMode(hdc, TRANSPARENT);
	::SetTextColor(hdc, active ? ColorText : ColorGrayText);

	// Window buttons
	const std::array<std::pair<int, const wchar_t *>, 3> buttons =
	{{
		{2, ::IsIconic(hwnd) ? L"2" : L"0"},
		{3, L"1"},
		{5, L"r"},
	}};
	HFONT symbolFont = ::CreateFont(-HighDPISupport::ScalePixels(11, hwnd), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, SYMBOL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, _T("Marlett"));
	auto oldFont = SelectFont(hdc, symbolFont);
	int textRight = titleRect.right;
	for(const auto &[index, glyph] : buttons)
	{
		CRect rect = info.rgrect[index];
		if((info.rgstate[index] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN | STATE_SYSTEM_UNAVAILABLE)) || rect.IsRectEmpty())
			continue;
		rect.OffsetRect(-origin);
		textRight = std::min(textRight, static_cast<int>(rect.left));
		::DrawTextW(hdc, glyph, 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	SelectFont(hdc, oldFont);
	DeleteFont(symbolFont);

	// Icon and title
	const int iconSize = HighDPISupport::ScalePixels(16, hwnd), padding = HighDPISupport::ScalePixels(4, hwnd);
	auto icon = reinterpret_cast<HICON>(::SendMessage(hwnd, WM_GETICON, ICON_SMALL, 0));
	if(!icon)
		icon = reinterpret_cast<HICON>(::GetClassLongPtr(hwnd, GCLP_HICONSM));
	if(!icon)
		icon = reinterpret_cast<HICON>(::GetClassLongPtr(hwnd, GCLP_HICON));
	CRect textRect{titleRect.left + padding, titleRect.top, textRight - padding, titleRect.bottom};
	if(icon)
	{
		::DrawIconEx(hdc, textRect.left, titleRect.top + (titleRect.Height() - iconSize) / 2, icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
		textRect.left += iconSize + padding;
	}
	CFont font;
	HighDPISupport::CreateGUIFont(font, hwnd);
	oldFont = SelectFont(hdc, font);
	::DrawTextW(hdc, GetText(hwnd).c_str(), -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	SelectFont(hdc, oldFont);
	::ReleaseDC(hwnd, hdc);
}


static bool IsActiveMDIChild(HWND hwnd)
{
	return reinterpret_cast<HWND>(::SendMessage(::GetParent(hwnd), WM_MDIGETACTIVE, 0, 0)) == hwnd;
}


// The group header text is always painted in dark blue, and its color cannot be changed.
static void PaintListViewGroupHeader(HWND hwnd, HDC hdc, int groupID)
{
	CRect rect{0, LVGGR_LABEL, 0, 0};
	std::array<wchar_t, 256> text{};
	LVGROUP group{};
	group.cbSize = sizeof(group);
	group.mask = LVGF_HEADER;
	group.pszHeader = text.data();
	group.cchHeader = static_cast<int>(text.size());
	if(!::SendMessage(hwnd, LVM_GETGROUPRECT, groupID, reinterpret_cast<LPARAM>(&rect))
	   || ::SendMessage(hwnd, LVM_GETGROUPINFO, groupID, reinterpret_cast<LPARAM>(&group)) == -1)
		return;
	// The visual style may use a slightly larger font than the control
	FillRectColor(hdc, {rect.left, rect.top, rect.right + rect.Height(), rect.bottom}, ColorWindow);
	::SetBkMode(hdc, TRANSPARENT);
	::SetTextColor(hdc, GetSysColor(COLOR_HOTLIGHT));
	const auto oldFont = SelectFont(hdc, GetFont(hwnd));
	::DrawTextW(hdc, text.data(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_NOCLIP);
	SelectFont(hdc, oldFont);
}


// By default, links ignore the text color provided by the parent window.
static void UpdateLinkColors(HWND hwnd)
{
	LITEM item{};
	item.mask = LIF_ITEMINDEX | LIF_STATE;
	item.stateMask = LIS_DEFAULTCOLORS;
	item.state = g_active ? LIS_DEFAULTCOLORS : 0;
	while(::SendMessage(hwnd, LM_SETITEM, 0, reinterpret_cast<LPARAM>(&item)))
		item.iLink++;
}


// Replaces the sunken 3D edge of windows with WS_EX_CLIENTEDGE and / or WS_EX_STATICEDGE style
static void PaintClientEdge(HWND hwnd, COLORREF innerColor)
{
	const DWORD exStyle = ::GetWindowLong(hwnd, GWL_EXSTYLE);
	if(!(exStyle & (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)))
		return;
	CRect rect;
	::GetWindowRect(hwnd, &rect);
	rect.OffsetRect(-rect.left, -rect.top);
	HDC hdc = ::GetWindowDC(hwnd);
	if(exStyle & WS_EX_STATICEDGE)
	{
		FrameRectColor(hdc, rect, (exStyle & WS_EX_CLIENTEDGE) ? ColorFace : ColorEdgeLight);
		rect.DeflateRect(1, 1);
	}
	if(exStyle & WS_EX_CLIENTEDGE)
	{
		FrameRectColor(hdc, rect, ColorEdgeLight);
		rect.DeflateRect(1, 1);
		for(int i = 1; i < ::GetSystemMetrics(SM_CXEDGE); i++)
		{
			FrameRectColor(hdc, rect, innerColor);
			rect.DeflateRect(1, 1);
		}
	}
	::ReleaseDC(hwnd, hdc);
}


/////////////////////////////////////////////////////////////////////////////
// Menu bar

static CRect GetMenuBarRect(HWND hwnd)
{
	MENUBARINFO info{};
	info.cbSize = sizeof(info);
	if(!::GetMenuBarInfo(hwnd, OBJID_MENU, 0, &info))
		return {};
	CRect windowRect, rect = info.rcBar;
	::GetWindowRect(hwnd, &windowRect);
	rect.OffsetRect(-windowRect.left, -windowRect.top);
	return rect;
}


static void DrawMenuBarItem(HWND hwnd, const UAHDRAWMENUITEM &item)
{
	std::array<wchar_t, 256> text{};
	MENUITEMINFOW info{};
	info.cbSize = sizeof(info);
	info.fMask = MIIM_STRING | MIIM_BITMAP;
	info.dwTypeData = text.data();
	info.cch = static_cast<UINT>(text.size() - 1);
	::GetMenuItemInfoW(item.um.hmenu, item.iPosition, TRUE, &info);

	HDC hdc = item.um.hdc;
	CRect rect = item.dis.rcItem;
	const UINT state = item.dis.itemState;
	COLORREF background = ColorFace;
	if(state & ODS_SELECTED)
		background = ColorPressed;
	else if(state & ODS_HOTLIGHT)
		background = ColorHot;
	FillRectColor(hdc, rect, background);
	::SetBkMode(hdc, TRANSPARENT);
	::SetTextColor(hdc, (state & (ODS_GRAYED | ODS_DISABLED | ODS_INACTIVE)) ? ColorGrayText : ColorText);

	if(info.hbmpItem == HBMMENU_SYSTEM)
	{
		// System menu of maximized MDI child window
		HICON icon = nullptr;
		HWND client = ::FindWindowEx(hwnd, nullptr, _T("MDIClient"), nullptr);
		if(HWND child = client ? reinterpret_cast<HWND>(::SendMessage(client, WM_MDIGETACTIVE, 0, 0)) : nullptr; child)
		{
			icon = reinterpret_cast<HICON>(::SendMessage(child, WM_GETICON, ICON_SMALL, 0));
			if(!icon)
				icon = reinterpret_cast<HICON>(::GetClassLongPtr(child, GCLP_HICONSM));
			if(!icon)
				icon = reinterpret_cast<HICON>(::GetClassLongPtr(child, GCLP_HICON));
		}
		const int size = std::min({HighDPISupport::ScalePixels(16, hwnd), static_cast<int>(rect.Width()), static_cast<int>(rect.Height())});
		if(icon)
			::DrawIconEx(hdc, rect.left + (rect.Width() - size) / 2, rect.top + (rect.Height() - size) / 2, icon, size, size, 0, nullptr, DI_NORMAL);
	} else if(info.hbmpItem == HBMMENU_MBAR_RESTORE || info.hbmpItem == HBMMENU_MBAR_MINIMIZE || info.hbmpItem == HBMMENU_MBAR_MINIMIZE_D || info.hbmpItem == HBMMENU_MBAR_CLOSE || info.hbmpItem == HBMMENU_MBAR_CLOSE_D)
	{
		// Window buttons of maximized MDI child window
		const wchar_t *glyph = L"r";
		if(info.hbmpItem == HBMMENU_MBAR_RESTORE)
			glyph = L"2";
		else if(info.hbmpItem == HBMMENU_MBAR_MINIMIZE || info.hbmpItem == HBMMENU_MBAR_MINIMIZE_D)
			glyph = L"0";
		HFONT font = ::CreateFont(-HighDPISupport::ScalePixels(11, hwnd), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, SYMBOL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, _T("Marlett"));
		const auto oldFont = SelectFont(hdc, font);
		::DrawTextW(hdc, glyph, 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		SelectFont(hdc, oldFont);
		DeleteFont(font);
	} else
	{
		::DrawTextW(hdc, text.data(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | ((state & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
	}
}


// There is a bright line between menu bar and client area that is not covered by the menu drawing messages
static void PaintMenuBarSeparator(HWND hwnd)
{
	if((::GetWindowLong(hwnd, GWL_STYLE) & WS_CHILD) || !::GetMenu(hwnd))
		return;
	CRect rect = GetMenuBarRect(hwnd);
	if(rect.IsRectEmpty())
		return;
	rect.top = rect.bottom;
	rect.bottom++;
	HDC hdc = ::GetWindowDC(hwnd);
	FillRectColor(hdc, rect, ColorFace);
	::ReleaseDC(hwnd, hdc);
}


/////////////////////////////////////////////////////////////////////////////
// Applying themes to windows

static ControlType GetControlType(HWND hwnd)
{
	static constexpr std::pair<const wchar_t *, ControlType> Classes[] =
	{
		{L"Button",             ControlType::Button},
		{L"ComboBox",           ControlType::ComboBox},
		{L"ComboLBox",          ControlType::ListBox},
		{L"Edit",               ControlType::Edit},
		{L"ListBox",            ControlType::ListBox},
		{L"MDIClient",          ControlType::MDIClient},
		{L"ScrollBar",          ControlType::ScrollBar},
		{L"Static",             ControlType::Static},
		{L"SysHeader32",        ControlType::Header},
		{L"SysLink",            ControlType::Link},
		{L"SysListView32",      ControlType::ListView},
		{L"SysTabControl32",    ControlType::Tab},
		{L"SysTreeView32",      ControlType::TreeView},
		{L"ToolbarWindow32",    ControlType::Toolbar},
		{L"msctls_progress32",  ControlType::Progress},
		{L"msctls_statusbar32", ControlType::StatusBar},
		{L"msctls_trackbar32",  ControlType::TrackBar},
		{L"msctls_updown32",    ControlType::UpDown},
		{L"tooltips_class32",   ControlType::Tooltip},
		{L"#32768",             ControlType::None},  // Menu
		{L"IME",                ControlType::None},
		{L"MSCTFIME UI",        ControlType::None},
	};
	std::array<wchar_t, 64> name{};
	::GetClassNameW(hwnd, name.data(), static_cast<int>(name.size()));
	for(const auto &[className, type] : Classes)
	{
		if(!::lstrcmpiW(name.data(), className))
			return type;
	}
	if(!::lstrcmpiW(name.data(), L"#32770"))
	{
		const bool isMessageBox = reinterpret_cast<HMODULE>(::GetWindowLongPtr(hwnd, GWLP_HINSTANCE)) == ::GetModuleHandle(_T("user32.dll"));
		return isMessageBox ? ControlType::MessageBox : ControlType::Dialog;
	}
	return ControlType::Window;
}


// Many MFC window classes are painted using a system color specified in their window class.
static void UpdateClassBrush(HWND hwnd)
{
	if(reinterpret_cast<HINSTANCE>(::GetClassLongPtr(hwnd, GCLP_HMODULE)) != ::AfxGetInstanceHandle())
		return;
	const ATOM atom = static_cast<ATOM>(::GetClassLongPtr(hwnd, GCW_ATOM));
	const auto original = g_originalClassBrushes.find(atom);
	if(g_active && original == g_originalClassBrushes.end())
	{
		const auto brush = reinterpret_cast<HBRUSH>(::GetClassLongPtr(hwnd, GCLP_HBRBACKGROUND));
		int index = -1;
		if(const auto value = reinterpret_cast<ULONG_PTR>(brush); value > 0 && value <= COLOR_MENUBAR + 1)
			index = static_cast<int>(value) - 1;
		else if(brush == ::GetSysColorBrush(COLOR_BTNFACE))
			index = COLOR_BTNFACE;
		else if(brush == ::GetSysColorBrush(COLOR_WINDOW) || (brush && brush == GetStockBrush(WHITE_BRUSH)))
			index = COLOR_WINDOW;
		if(index < 0)
			return;
		g_originalClassBrushes[atom] = brush;
		::SetClassLongPtr(hwnd, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetSysColorBrush(index)));
	} else if(!g_active && original != g_originalClassBrushes.end())
	{
		::SetClassLongPtr(hwnd, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(original->second));
		g_originalClassBrushes.erase(original);
	}
}


static void SetTitleBarTheme(HWND hwnd)
{
	if((::GetWindowLong(hwnd, GWL_STYLE) & WS_CHILD) || !SystemFunctions::Get().DwmSetWindowAttribute)
		return;
	const BOOL dark = g_active ? TRUE : FALSE;
	// DWMWA_USE_IMMERSIVE_DARK_MODE; had a different value before it was officially documented
	if(FAILED(SystemFunctions::Get().DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark))))
		SystemFunctions::Get().DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
}


static void ApplyTheme(HWND hwnd, ControlType type)
{
	SystemFunctions::Get().AllowDarkModeForWindow(hwnd, g_active ? TRUE : FALSE);

	const wchar_t *theme = L"DarkMode_Explorer";
	switch(type)
	{
	case ControlType::ComboBox:
		theme = L"DarkMode_CFD";
		break;
	case ControlType::Edit:
		if(!(::GetWindowLong(hwnd, GWL_STYLE) & ES_MULTILINE))
			theme = L"DarkMode_CFD";
		break;
	case ControlType::Header:
		theme = L"DarkMode_ItemsView";
		break;
	case ControlType::Progress:
		// Colors can only be changed if visual styles are disabled
		theme = L"";
		break;
	}
	::SetWindowTheme(hwnd, g_active ? theme : nullptr, (g_active && !theme[0]) ? theme : nullptr);

	switch(type)
	{
	case ControlType::Window:
		UpdateClassBrush(hwnd);
		SetTitleBarTheme(hwnd);
		break;
	case ControlType::Dialog:
	case ControlType::MessageBox:
		if(g_active)
			::EnableThemeDialogTexture(hwnd, ETDT_DISABLE);
		SetTitleBarTheme(hwnd);
		break;
	case ControlType::ComboBox:
		{
			COMBOBOXINFO info{};
			info.cbSize = sizeof(info);
			if(::GetComboBoxInfo(hwnd, &info) && info.hwndList)
			{
				SystemFunctions::Get().AllowDarkModeForWindow(info.hwndList, g_active ? TRUE : FALSE);
				::SetWindowTheme(info.hwndList, g_active ? L"DarkMode_Explorer" : nullptr, nullptr);
			}
		}
		break;
	case ControlType::ListView:
		ListView_SetBkColor(hwnd, GetSysColor(COLOR_WINDOW));
		ListView_SetTextBkColor(hwnd, GetSysColor(COLOR_WINDOW));
		ListView_SetTextColor(hwnd, GetSysColor(COLOR_WINDOWTEXT));
		break;
	case ControlType::TreeView:
		TreeView_SetBkColor(hwnd, g_active ? ColorWindow : static_cast<COLORREF>(-1));
		TreeView_SetTextColor(hwnd, g_active ? ColorText : static_cast<COLORREF>(-1));
		TreeView_SetLineColor(hwnd, g_active ? ColorGrayText : CLR_DEFAULT);
		break;
	case ControlType::Link:
		UpdateLinkColors(hwnd);
		break;
	case ControlType::Progress:
		::SendMessage(hwnd, PBM_SETBKCOLOR, 0, g_active ? ColorWindow : CLR_DEFAULT);
		::SendMessage(hwnd, PBM_SETBARCOLOR, 0, g_active ? RGB(0x06, 0xB0, 0x25) : CLR_DEFAULT);
		break;
	}
}


/////////////////////////////////////////////////////////////////////////////
// Window procedures

// Handles notifications from child controls. Returns true if the message was handled.
static bool HandleCustomDraw(const NMHDR &hdr, LRESULT &result)
{
	if(hdr.code != static_cast<UINT>(NM_CUSTOMDRAW) || !g_windows.count(hdr.hwndFrom))
		return false;

	switch(GetControlType(hdr.hwndFrom))
	{
	case ControlType::ListView:
		{
			const auto &draw = reinterpret_cast<const NMLVCUSTOMDRAW &>(hdr);
			if(draw.dwItemType != LVCDI_GROUP)
				return false;
			if(draw.nmcd.dwDrawStage == CDDS_PREPAINT)
			{
				result = CDRF_NOTIFYPOSTPAINT;
				return true;
			} else if(draw.nmcd.dwDrawStage == CDDS_POSTPAINT)
			{
				PaintListViewGroupHeader(hdr.hwndFrom, draw.nmcd.hdc, static_cast<int>(draw.nmcd.dwItemSpec));
				result = CDRF_DODEFAULT;
				return true;
			}
		}
		break;

	case ControlType::Header:
		{
			const auto &draw = reinterpret_cast<const NMCUSTOMDRAW &>(hdr);
			if(draw.dwDrawStage == CDDS_PREPAINT)
			{
				result = CDRF_NOTIFYITEMDRAW;
				return true;
			} else if(draw.dwDrawStage == CDDS_ITEMPREPAINT)
			{
				::SetTextColor(draw.hdc, ColorText);
				result = CDRF_DODEFAULT;
				return true;
			}
		}
		break;

	case ControlType::Toolbar:
		{
			auto &draw = const_cast<NMTBCUSTOMDRAW &>(reinterpret_cast<const NMTBCUSTOMDRAW &>(hdr));
			if(draw.nmcd.dwDrawStage == CDDS_PREPAINT)
			{
				result = CDRF_NOTIFYITEMDRAW;
				return true;
			} else if(draw.nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
			{
				const DWORD style = ::GetWindowLong(hdr.hwndFrom, GWL_STYLE);
				const UINT state = draw.nmcd.uItemState;
				const bool flat = (style & TBSTYLE_FLAT) != 0, pressed = (state & (CDIS_SELECTED | CDIS_CHECKED)) != 0;
				CRect rect = draw.nmcd.rc;
				if(state & CDIS_SELECTED)
					FillRectColor(draw.nmcd.hdc, rect, ColorPressed);
				else if(state & (CDIS_CHECKED | CDIS_HOT))
					FillRectColor(draw.nmcd.hdc, rect, ColorHot);
				if(!flat || pressed || (state & CDIS_HOT))
					DarkMode::DrawEdge(draw.nmcd.hdc, &rect, pressed ? BDR_SUNKENOUTER : BDR_RAISEDOUTER, BF_RECT);
				draw.clrText = (state & (CDIS_DISABLED | CDIS_GRAYED)) ? ColorGrayText : ColorText;
				result = TBCDRF_USECDCOLORS | TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET;
				return true;
			}
		}
		break;

	case ControlType::TrackBar:
		{
			const auto &draw = reinterpret_cast<const NMCUSTOMDRAW &>(hdr);
			if(draw.dwDrawStage == CDDS_PREPAINT)
			{
				result = CDRF_NOTIFYITEMDRAW;
				return true;
			} else if(draw.dwDrawStage == CDDS_ITEMPREPAINT && draw.dwItemSpec == TBCD_CHANNEL)
			{
				FillRectColor(draw.hdc, draw.rc, ColorEdgeLight);
				FrameRectColor(draw.hdc, draw.rc, ColorBorder);
				result = CDRF_SKIPDEFAULT;
				return true;
			}
		}
		break;
	}
	return false;
}


// Handles WM_CTLCOLOR* messages. Returns nullptr if the message was not handled.
static HBRUSH HandleControlColor(UINT msg, HDC hdc, HWND control)
{
	int background = COLOR_BTNFACE;
	switch(msg)
	{
	case WM_CTLCOLOREDIT:
	case WM_CTLCOLORLISTBOX:
		background = COLOR_WINDOW;
		break;
	case WM_CTLCOLORDLG:
	case WM_CTLCOLORMSGBOX:
	case WM_CTLCOLORSTATIC:
	case WM_CTLCOLORBTN:
		break;
	default:
		return nullptr;
	}
	if(::GetProp(control, CustomColorsProp))
		return nullptr;
	const int textColor = (GetControlType(control) == ControlType::Link) ? COLOR_HOTLIGHT : COLOR_WINDOWTEXT;
	::SetTextColor(hdc, GetSysColor(::IsWindowEnabled(control) ? textColor : COLOR_GRAYTEXT));
	::SetBkColor(hdc, GetSysColor(background));
	return GetSysColorBrush(background);
}


static LRESULT CALLBACK SubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR refData)
{
	const auto type = static_cast<ControlType>(refData);

	if(msg == WM_CREATE)
	{
		const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
		if(result != -1 && g_active)
			ApplyTheme(hwnd, type);
		return result;
	} else if(msg == WM_NCDESTROY)
	{
		::RemoveWindowSubclass(hwnd, SubclassProc, id);
		::RemoveProp(hwnd, CustomColorsProp);
		g_windows.erase(hwnd);
		return ::DefSubclassProc(hwnd, msg, wParam, lParam);
	}

	if(!g_active)
		return ::DefSubclassProc(hwnd, msg, wParam, lParam);

	// Messages from child controls
	if(msg >= WM_CTLCOLORMSGBOX && msg <= WM_CTLCOLORSTATIC)
	{
		// Combo boxes forward the messages of their children to their own parent.
		if(type != ControlType::ComboBox)
		{
			if(HBRUSH brush = HandleControlColor(msg, reinterpret_cast<HDC>(wParam), reinterpret_cast<HWND>(lParam)); brush)
				return reinterpret_cast<LRESULT>(brush);
		}
		return ::DefSubclassProc(hwnd, msg, wParam, lParam);
	} else if(msg == WM_NOTIFY && lParam)
	{
		if(LRESULT result = 0; HandleCustomDraw(*reinterpret_cast<const NMHDR *>(lParam), result))
		{
			// This replaces the window procedure, not the dialog procedure, so there is no need for DWLP_MSGRESULT in dialogs.
			return result;
		}
		return ::DefSubclassProc(hwnd, msg, wParam, lParam);
	}

	if(type == ControlType::Window && IsMDIChildFrame(hwnd))
	{
		switch(msg)
		{
		case WM_NCPAINT:
		case WM_NCUAHDRAWCAPTION:
		case WM_NCUAHDRAWFRAME:
			PaintMDIChildFrame(hwnd, IsActiveMDIChild(hwnd));
			return 0;
		case WM_NCACTIVATE:
			{
				// Do not paint the default frame
				const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, -1);
				PaintMDIChildFrame(hwnd, wParam != FALSE);
				return result;
			}
		case WM_SETTEXT:
		case WM_SETICON:
		case WM_NCMOUSEMOVE:
		case WM_NCMOUSELEAVE:
		case WM_NCLBUTTONDOWN:
			{
				// These may update the caption without sending WM_NCPAINT
				const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
				if(::IsWindow(hwnd) && IsMDIChildFrame(hwnd))
					PaintMDIChildFrame(hwnd, IsActiveMDIChild(hwnd));
				return result;
			}
		}
	}

	switch(type)
	{
	case ControlType::Window:
	case ControlType::Dialog:
		switch(msg)
		{
		case WM_ERASEBKGND:
			if(type == ControlType::Window && IsMFCControlBar(hwnd))
			{
				FillBackground(reinterpret_cast<HDC>(wParam));
				return TRUE;
			}
			break;
		case WM_UAHDRAWMENU:
			FillRectColor(reinterpret_cast<const UAHMENU *>(lParam)->hdc, GetMenuBarRect(hwnd), ColorFace);
			return 0;
		case WM_UAHDRAWMENUITEM:
			DrawMenuBarItem(hwnd, *reinterpret_cast<const UAHDRAWMENUITEM *>(lParam));
			return 0;
		case WM_NCPAINT:
		case WM_NCACTIVATE:
			if(msg == WM_NCPAINT && type == ControlType::Window && IsMFCControlBar(hwnd))
			{
				PaintNonClientBackground(hwnd);
				return 0;
			} else
			{
				const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
				PaintMenuBarSeparator(hwnd);
				PaintClientEdge(hwnd, ColorFace);
				return result;
			}
		case WM_INITDIALOG:
		case WM_SHOWWINDOW:
			if(type == ControlType::Dialog)
			{
				// Property pages have the light tab background texture enabled by default
				::EnableThemeDialogTexture(hwnd, ETDT_DISABLE);
			}
			break;
		}
		break;

	case ControlType::MessageBox:
		if(msg == WM_ERASEBKGND)
		{
			CRect rect;
			::GetClientRect(hwnd, &rect);
			FillRectColor(reinterpret_cast<HDC>(wParam), rect, ColorFace);
			return TRUE;
		} else if(msg == WM_PAINT)
		{
			// Message boxes paint their background here as well
			PAINTSTRUCT ps;
			::BeginPaint(hwnd, &ps);
			FillRectColor(ps.hdc, ps.rcPaint, ColorFace);
			::EndPaint(hwnd, &ps);
			return 0;
		}
		break;

	case ControlType::MDIClient:
		if(msg == WM_ERASEBKGND)
		{
			CRect rect;
			::GetClientRect(hwnd, &rect);
			FillRectColor(reinterpret_cast<HDC>(wParam), rect, ColorWorkspace);
			return TRUE;
		} else if(msg == WM_NCPAINT)
		{
			const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
			PaintClientEdge(hwnd, ColorWorkspace);
			return result;
		}
		break;

	case ControlType::Button:
		{
			const DWORD style = ::GetWindowLong(hwnd, GWL_STYLE);
			const bool isGroupBox = (style & BS_TYPEMASK) == BS_GROUPBOX;
			if(!isGroupBox && !IsCheckBoxOrRadioButton(style))
				break;
			switch(msg)
			{
			case WM_PAINT:
			case WM_PRINTCLIENT:
				if(isGroupBox)
					PaintControl(hwnd, wParam, false, [hwnd](HDC hdc, const CRect &rect) { PaintGroupBox(hwnd, hdc, rect); });
				else
					PaintControl(hwnd, wParam, true, [hwnd](HDC hdc, const CRect &rect) { PaintCheckBox(hwnd, hdc, rect); });
				return 0;
			case WM_ERASEBKGND:
				if(!isGroupBox)
					return TRUE;
				break;
			case WM_ENABLE:
			case WM_SETTEXT:
			case WM_UPDATEUISTATE:
			case WM_SETFOCUS:
			case WM_KILLFOCUS:
			case BM_SETSTATE:
			case BM_SETCHECK:
				{
					// The control might paint itself without waiting for WM_PAINT
					const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
					::InvalidateRect(hwnd, nullptr, FALSE);
					return result;
				}
			}
		}
		break;

	case ControlType::Static:
		if(msg == WM_PAINT || msg == WM_PRINTCLIENT)
		{
			const DWORD style = ::GetWindowLong(hwnd, GWL_STYLE);
			if(IsEtchedLine(style))
			{
				PaintControl(hwnd, wParam, false, [hwnd](HDC hdc, const CRect &rect) { PaintEtchedLine(hwnd, hdc, rect); });
				return 0;
			} else if((style & WS_DISABLED) && IsPlainText(style))
			{
				PaintControl(hwnd, wParam, true, [hwnd](HDC hdc, const CRect &rect) { PaintDisabledText(hwnd, hdc, rect); });
				return 0;
			}
		}
		break;

	case ControlType::Edit:
	case ControlType::ListBox:
	case ControlType::ListView:
	case ControlType::TreeView:
		if(msg == WM_NCPAINT && (type != ControlType::Edit || (::GetWindowLong(hwnd, GWL_STYLE) & ES_MULTILINE) || (::GetWindowLong(hwnd, GWL_EXSTYLE) & WS_EX_STATICEDGE)))
		{
			const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
			PaintClientEdge(hwnd, ColorWindow);
			return result;
		}
		break;

	case ControlType::Tab:
		if(msg == WM_ERASEBKGND)
			return TRUE;
		if(msg == WM_NCPAINT)
		{
			const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
			PaintClientEdge(hwnd, ColorFace);
			return result;
		}
		if(msg == WM_PAINT || msg == WM_PRINTCLIENT)
		{
			PaintControl(hwnd, wParam, true, [hwnd](HDC hdc, const CRect &rect) { PaintTabControl(hwnd, hdc, rect); });
			return 0;
		}
		break;

	case ControlType::StatusBar:
		if(msg == WM_ERASEBKGND)
			return TRUE;
		if(msg == WM_PAINT || msg == WM_PRINTCLIENT)
		{
			PaintControl(hwnd, wParam, true, [hwnd](HDC hdc, const CRect &rect) { PaintStatusBar(hwnd, hdc, rect); });
			return 0;
		}
		break;

	case ControlType::Toolbar:
		if(msg == WM_ERASEBKGND)
		{
			FillBackground(reinterpret_cast<HDC>(wParam));
			return TRUE;
		} else if(msg == WM_NCPAINT)
		{
			PaintNonClientBackground(hwnd);
			return 0;
		}
		break;

	case ControlType::Link:
		if(msg == WM_SETTEXT)
		{
			const LRESULT result = ::DefSubclassProc(hwnd, msg, wParam, lParam);
			UpdateLinkColors(hwnd);
			return result;
		}
		break;
	}

	return ::DefSubclassProc(hwnd, msg, wParam, lParam);
}


static bool IsSubclassed(HWND hwnd)
{
	DWORD_PTR refData = 0;
	return ::GetWindowSubclass(hwnd, SubclassProc, SubclassID, &refData) != FALSE;
}


// Decide if a window that is about to be created belongs to us, as opposed to the shell or a third-party plugin that is running on our GUI thread.
static bool IsOwnWindow(const CREATESTRUCT &cs)
{
	if((cs.style & WS_CHILD) && cs.hwndParent && cs.hwndParent != HWND_MESSAGE)
		return IsSubclassed(cs.hwndParent);

	const HMODULE module = cs.hInstance;
	return module == ::AfxGetInstanceHandle()
	       || module == nullptr
	       || module == ::GetModuleHandle(_T("user32.dll"))
	       || module == ::GetModuleHandle(_T("comctl32.dll"))
	       || (g_commonDialogs > 0 && module == ::GetModuleHandle(_T("comdlg32.dll")));
}


static LRESULT CALLBACK CreateHookProc(int code, WPARAM wParam, LPARAM lParam)
{
	// MFC installs its own window procedures in a hook as well. It needs to do that first, so that we get to see all messages before MFC does.
	const LRESULT result = ::CallNextHookEx(g_hook, code, wParam, lParam);
	if(code == HCBT_CREATEWND && !result)
	{
		HWND hwnd = reinterpret_cast<HWND>(wParam);
		const CREATESTRUCT &cs = *reinterpret_cast<const CBT_CREATEWND *>(lParam)->lpcs;
		if(IsOwnWindow(cs))
		{
			const auto type = GetControlType(hwnd);
			if(type != ControlType::None && ::SetWindowSubclass(hwnd, SubclassProc, SubclassID, static_cast<DWORD_PTR>(type)))
				g_windows.insert(hwnd);
		}
	}
	return result;
}


/////////////////////////////////////////////////////////////////////////////
// Public interface

static void SetAppMode()
{
	enum { AppModeDefault = 0, AppModeForceDark = 2 };
	SystemFunctions::Get().SetPreferredAppMode(g_active ? AppModeForceDark : AppModeDefault);
	SystemFunctions::Get().FlushMenuThemes();
}


void Initialize(DarkModePreference preference)
{
	MPT_ASSERT(g_hook == nullptr);
	if(!SystemFunctions::Get().supported)
		return;
	g_active = ShouldUse(preference);
	if(g_active)
		SetAppMode();
	// Always required even in light mode, as the user may switch to dark mode later.
	g_hook = ::SetWindowsHookEx(WH_CBT, CreateHookProc, nullptr, ::GetCurrentThreadId());
}


bool Update(DarkModePreference preference)
{
	const bool active = ShouldUse(preference);
	if(active == g_active || !g_hook)
		return false;
	g_active = active;
	SetAppMode();
	const auto windows = g_windows;  // Applying a theme might cause windows to be created or destroyed
	for(HWND hwnd : windows)
	{
		DWORD_PTR refData = 0;
		if(g_windows.count(hwnd) && ::GetWindowSubclass(hwnd, SubclassProc, SubclassID, &refData))
			ApplyTheme(hwnd, static_cast<ControlType>(refData));
	}
	for(HWND hwnd : windows)
	{
		if(!g_windows.count(hwnd) || (::GetWindowLong(hwnd, GWL_STYLE) & WS_CHILD))
			continue;
		::SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
		// Paint everything right now, so that controls which paint themselves in response to later updates are not erased again by their parents.
		::RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
	}
	return true;
}


void ExcludeChildren(HWND hwnd)
{
	::RemoveWindowSubclass(hwnd, SubclassProc, SubclassID);
	g_windows.erase(hwnd);
}


void KeepCustomColors(HWND hwnd)
{
	::SetProp(hwnd, CustomColorsProp, reinterpret_cast<HANDLE>(1));
}


void CheckListBox::DrawItem(DRAWITEMSTRUCT *drawItem)
{
	if(!g_active || static_cast<int>(drawItem->itemID) < 0)
	{
		CCheckListBox::DrawItem(drawItem);
		return;
	}

	// The check box has already been painted at this point, and was removed from the item rectangle.
	CDC &dc = *CDC::FromHandle(drawItem->hDC);
	const bool enabled = IsWindowEnabled() && IsEnabled(drawItem->itemID);
	const bool selected = enabled && (drawItem->itemState & ODS_SELECTED);
	const CRect rect = drawItem->rcItem;
	if(drawItem->itemAction & (ODA_DRAWENTIRE | ODA_SELECT))
	{
		CString text;
		GetText(drawItem->itemID, text);
		dc.FillSolidRect(rect, GetSysColor(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW));
		dc.SetTextColor(GetSysColor(enabled ? (selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT) : COLOR_GRAYTEXT));
		CRect textRect = rect;
		dc.DrawText(text, textRect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
	}
	if(drawItem->itemAction & ODA_FOCUS)
		dc.DrawFocusRect(rect);
}


CommonDialogScope::CommonDialogScope() { g_commonDialogs++; }
CommonDialogScope::~CommonDialogScope() { g_commonDialogs--; }


}  // namespace DarkMode


OPENMPT_NAMESPACE_END
