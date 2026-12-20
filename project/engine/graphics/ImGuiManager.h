#pragma once

#include <Windows.h>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_impl_dx12.h"
#include "externals/imgui/imgui_impl_win32.h"
#endif

class DirectXCommon;
class SrvDescriptorManager;

// ImGuiのコンテキストとWin32・DX12バックエンドを管理する。
// ウィジェットの内容は呼び出し側が定義する。USE_IMGUIがない構成では何もしない。
class ImGuiManager {
public:
	ImGuiManager() = default;
	ImGuiManager(const ImGuiManager&) = delete;
	ImGuiManager& operator=(const ImGuiManager&) = delete;

	// ウィンドウ・DirectX・共有SRVヒープが準備できてから呼ぶ。
	void Initialize(HWND hwnd, DirectXCommon& dxCommon, SrvDescriptorManager& srvDescriptors);
	// GPUの完了を待った後、共有SRVヒープとDirectXを破棄する前に呼ぶ。
	void Finalize();

	void Begin(); // ウィジェットの受付を開始する。
	void End();   // 受付を終了し、描画データを確定する。
	void Draw();  // DirectXのフレーム記録中に、確定済みのUIを描画する。

	// WinAppのWindowProcから転送する。未初期化時や未処理のメッセージでは0を返す。
	static LRESULT HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

private:
#ifdef USE_IMGUI
	enum class FrameState { Idle, Building, Ready };

	ImGuiContext* context_ = nullptr; // このクラスが生成・破棄するコンテキスト。
	DirectXCommon* dxCommon_ = nullptr; // 借用。Drawで現在のコマンドリストを取得する。
	SrvDescriptorManager* srvDescriptors_ = nullptr; // 借用。バックエンドとゲームでヒープを共有する。
	FrameState frameState_ = FrameState::Idle;
#endif
};
