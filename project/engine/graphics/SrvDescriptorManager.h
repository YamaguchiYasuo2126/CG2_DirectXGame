#pragma once

#include <cstdint>
#include <queue>
#include <vector>
#include <d3d12.h>
#include <wrl.h>

class DirectXCommon;

// SRVヒープと番号だけを所有する。画像・バッファ本体の寿命は各利用者が管理する。
// Allocate/Freeを含め、操作は描画スレッドから行う。
class SrvDescriptorManager {
public:
	static constexpr uint32_t kMaxDescriptorCount = 512;
	static constexpr uint32_t kInvalidIndex = UINT32_MAX;

	SrvDescriptorManager() = default;
	SrvDescriptorManager(const SrvDescriptorManager&) = delete;
	SrvDescriptorManager& operator=(const SrvDescriptorManager&) = delete;

	// DirectX初期化後に一度呼ぶ。0番も通常の空き番号として扱い、ImGui専用には予約しない。
	void Initialize(DirectXCommon* dxCommon, uint32_t capacity = kMaxDescriptorCount);
	// 全利用者がFreeした後に呼ぶ。GPU完了を待ち、未返却の番号があれば例外で検出する。
	void Finalize();

	uint32_t Allocate(); // 完了済みの解放を回収し、空きリストから番号を一つ取り出す。
	// Free後にその番号で描画を記録しない。参照先のResource本体もGPU完了まで保持すること。
	void Free(uint32_t index); // 二重解放を拒否し、記録中のフレーム/転送が完了するまで再利用を保留。
	void CollectGarbage(); // 完了フェンス以下の番号だけを空きリストへ戻す。
	bool CanAllocate();
	bool IsAllocated(uint32_t index) const;
	uint32_t GetCapacity() const { return static_cast<uint32_t>(states_.size()); }
	uint32_t GetAllocatedCount() const { return allocatedCount_; }
	// 診断用の現在値。完了済みの解放もCollectGarbageするまではPendingに含む。
	uint32_t GetPendingCount() const { return static_cast<uint32_t>(pending_.size()); }
	uint32_t GetFreeCount() const { return static_cast<uint32_t>(freeIndices_.size()); }

	D3D12_CPU_DESCRIPTOR_HANDLE GetCpuHandle(uint32_t index) const;
	D3D12_GPU_DESCRIPTOR_HANDLE GetGpuHandle(uint32_t index) const;
	// ImGuiの解放コールバック用。範囲・アラインメント・CPU/GPU番号の一致を検証する。
	uint32_t GetIndexFromHandles(D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE gpu) const;
	ID3D12DescriptorHeap* GetHeap() const { return descriptorHeap_.Get(); }

	void CreateTexture2DSrv(uint32_t index, ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels);
	void CreateStructuredBufferSrv(uint32_t index, ID3D12Resource* resource, UINT elements, UINT stride);
	void BindHeap(); // DirectXCommon::BeginFrame後に呼び、共有SRVヒープを描画用に設定する。
	void SetGraphicsRootDescriptorTable(UINT rootParameterIndex, uint32_t index);

private:
	enum class State : uint8_t { Free, Allocated, Pending };
	struct PendingDescriptor {
		uint32_t index;
		uint64_t fenceValue; // この値までGPUが完了した後に再利用可能。
	};
	void RequireInitialized() const;
	void ValidateAllocated(uint32_t index) const;

	DirectXCommon* dxCommon_ = nullptr; // 借用。SRV管理より後に終了する。
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptorHeap_;
	uint32_t descriptorSize_ = 0; // CPU/GPUハンドルを1要素進めるバイト数。
	uint32_t allocatedCount_ = 0; // Free待ちを除いた、利用者が所有中の番号数。
	std::vector<State> states_;
	std::queue<uint32_t> freeIndices_; // 未使用・GPU完了済みの番号。FIFOで再利用する。
	std::queue<PendingDescriptor> pending_; // Free済みだが、まだGPUが参照し得る番号。
};
