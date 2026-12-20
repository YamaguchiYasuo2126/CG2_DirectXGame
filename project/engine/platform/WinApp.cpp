#include "WinApp.h"
#include "ImGuiManager.h"

void WinApp::Initialize()
{
	// COMを利用するDirectX関連APIのために、アプリ全体で一度だけ初期化します。
	CoInitializeEx(0, COINIT_MULTITHREADED);

	// Windowsへ登録するWindowClassを作成します。
	windowClass_.lpfnWndProc = WindowProc;
	windowClass_.lpszClassName = L"CG2WindowClass";
	windowClass_.hInstance = GetModuleHandle(nullptr);
	windowClass_.hCursor = LoadCursor(nullptr, IDC_ARROW);
	RegisterClass(&windowClass_);

	// クライアント領域が指定サイズになるよう、外枠込みのウィンドウサイズへ変換します。
	RECT windowRect = { 0, 0, kClientWidth, kClientHeight };
	AdjustWindowRect(&windowRect, WS_OVERLAPPEDWINDOW, false);

	// 実際のWindowを作成して表示します。
	hwnd_ = CreateWindow(
		windowClass_.lpszClassName,
		L"GameEngine",
		WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT,
		CW_USEDEFAULT,
		windowRect.right - windowRect.left,
		windowRect.bottom - windowRect.top,
		nullptr,
		nullptr,
		windowClass_.hInstance,
		nullptr);

	ShowWindow(hwnd_, SW_SHOW);
}

void WinApp::Finalize() 
{
	if (hwnd_ != nullptr && IsWindow(hwnd_))
	{
		DestroyWindow(hwnd_);
	}
	hwnd_ = nullptr;
	CoUninitialize();
}

bool WinApp::ProcessMessage() {
	MSG msg{};
	// 溜まっているWindowsメッセージを全て処理します。
	while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
		if (msg.message == WM_QUIT) {
			return false;
		}
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}
	return true;
}

LRESULT CALLBACK WinApp::WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
	// ImGuiが処理したメッセージは、その結果をWindowsへ返します。
	if (const LRESULT result = ImGuiManager::HandleWindowMessage(hwnd, msg, wparam, lparam)) {
		return result;
	}

	switch (msg) {
	case WM_DESTROY:
		// Windowが閉じられたら、メインループへ終了を知らせます。
		PostQuitMessage(0);
		return 0;
	}

	return DefWindowProc(hwnd, msg, wparam, lparam);
}
