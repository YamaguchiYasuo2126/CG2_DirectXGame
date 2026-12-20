#include "ImGuiManager.h"

#ifdef USE_IMGUI
#include "DirectXCommon.h"
#include "SrvDescriptorManager.h"
#include <cassert>
#include <stdexcept>

// バックエンドのヘッダーでは、Windows.hへの依存を避けるため宣言されていない。
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
#endif

void ImGuiManager::Initialize([[maybe_unused]] HWND hwnd, [[maybe_unused]] DirectXCommon& dxCommon,
	[[maybe_unused]] SrvDescriptorManager& srvDescriptors) {
#ifdef USE_IMGUI
	if (ImGui::GetCurrentContext() != nullptr || context_ != nullptr) {
		throw std::logic_error("ImGui supports one context in this application");
	}
	if (hwnd == nullptr || dxCommon.GetDevice() == nullptr || dxCommon.GetCommandQueue() == nullptr ||
		srvDescriptors.GetHeap() == nullptr) {
		throw std::logic_error("Initialize the window, DirectX and the SRV heap before ImGui");
	}

	IMGUI_CHECKVERSION();
	context_ = ImGui::CreateContext();
	ImGui::StyleColorsDark();
	if (!ImGui_ImplWin32_Init(hwnd)) {
		ImGui::DestroyContext(context_);
		context_ = nullptr;
		throw std::runtime_error("ImGui Win32 initialization failed");
	}

	// アプリと同じ描画形式・コマンドキュー・SRVヒープをバックエンドに渡す。
	ImGui_ImplDX12_InitInfo info{};
	info.Device = dxCommon.GetDevice();
	info.CommandQueue = dxCommon.GetCommandQueue();
	info.NumFramesInFlight = static_cast<int>(dxCommon.GetBackBufferCount());
	info.RTVFormat = dxCommon.GetRenderTargetFormat();
	info.DSVFormat = DXGI_FORMAT_UNKNOWN; // 最前面のUIは深度テストを使用しない。
	info.SrvDescriptorHeap = srvDescriptors.GetHeap();
	info.UserData = &srvDescriptors;

	// フォント等のSRVも共有ヒープから確保し、固定の番号は予約しない。
	info.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* init,
		D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
		auto* descriptors = static_cast<SrvDescriptorManager*>(init->UserData);
		const uint32_t index = descriptors->Allocate();
		*cpu = descriptors->GetCpuHandle(index);
		*gpu = descriptors->GetGpuHandle(index);
	};
	// 返されたハンドルから番号を逆算し、GPUの完了を考慮した再利用を管理側に任せる。
	info.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* init,
		D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE gpu) {
		auto* descriptors = static_cast<SrvDescriptorManager*>(init->UserData);
		descriptors->Free(descriptors->GetIndexFromHandles(cpu, gpu));
	};
	if (!ImGui_ImplDX12_Init(&info)) {
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext(context_);
		context_ = nullptr;
		throw std::runtime_error("ImGui DX12 initialization failed");
	}
	dxCommon_ = &dxCommon;
	srvDescriptors_ = &srvDescriptors;
#endif
}

void ImGuiManager::Finalize() {
#ifdef USE_IMGUI
	if (context_ == nullptr) {
		return;
	}
	assert(frameState_ == FrameState::Idle);
	// DX12の終了時にSRV解放コールバックが呼ばれるため、共有ヒープはまだ生存している必要がある。
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext(context_);
	context_ = nullptr;
	dxCommon_ = nullptr;
	srvDescriptors_ = nullptr;
#endif
}

void ImGuiManager::Begin() {
#ifdef USE_IMGUI
	assert(context_ != nullptr && frameState_ == FrameState::Idle);
	// 各バックエンドを準備してから、ウィジェットの受付を開始する。
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	frameState_ = FrameState::Building;
#endif
}

void ImGuiManager::End() {
#ifdef USE_IMGUI
	assert(frameState_ == FrameState::Building);
	// Renderは描画データを組み立てるだけで、DirectXへのコマンド記録はDrawで行う。
	ImGui::Render();
	frameState_ = FrameState::Ready;
#endif
}

void ImGuiManager::Draw() {
#ifdef USE_IMGUI
	assert(frameState_ == FrameState::Ready);
	// 初期化時に渡したヒープをバインドして、ImGuiのGPUハンドルを有効にする。
	srvDescriptors_->BindHeap();
	ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), dxCommon_->GetCommandList());
	frameState_ = FrameState::Idle;
#endif
}

LRESULT ImGuiManager::HandleWindowMessage([[maybe_unused]] HWND hwnd, [[maybe_unused]] UINT msg,
	[[maybe_unused]] WPARAM wparam, [[maybe_unused]] LPARAM lparam) {
#ifdef USE_IMGUI
	// CreateWindowやウィンドウ破棄の最中にもメッセージが届く。
	if (ImGui::GetCurrentContext() != nullptr) {
		return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam);
	}
#endif
	return 0;
}
