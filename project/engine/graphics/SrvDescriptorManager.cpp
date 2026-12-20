#include "SrvDescriptorManager.h"

#include <stdexcept>
#include <utility>
#include "DirectXCommon.h"
#include "DirectXResource.h"

void SrvDescriptorManager::Initialize(DirectXCommon* dxCommon, uint32_t capacity) {
	// 初期化済みデバイスを借用する。二重初期化で使用中のヒープを置き換えない。
	if (dxCommon == nullptr || dxCommon->GetDevice() == nullptr || dxCommon_ != nullptr) {
		throw std::logic_error("SrvDescriptorManager needs an initialized device and one Initialize call");
	}
	if (capacity == 0 || capacity > kMaxDescriptorCount) {
		throw std::invalid_argument("Invalid SRV heap capacity");
	}
	// 描画時にシェーダーから読み取れる共有ヒープを作る。画像やバッファ本体はここでは作らない。
	auto heap = DirectXResource::CreateDescriptorHeap(dxCommon->GetDevice(),
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity, true);
	// 0番を含む全番号を空きリストへ入れる。ImGuiも他の利用者と同じリストから確保する。
	states_.assign(capacity, State::Free);
	freeIndices_ = {};
	pending_ = {};
	for (uint32_t i = 0; i < capacity; ++i) { freeIndices_.push(i); }
	// ハンドルの間隔はデバイスから取得する。C++のハンドル型のsizeofとは別の値。
	descriptorSize_ = dxCommon->GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	descriptorHeap_ = std::move(heap);
	allocatedCount_ = 0;
	dxCommon_ = dxCommon;
}

void SrvDescriptorManager::Finalize() {
	if (dxCommon_ == nullptr) { return; }
	// GPUの参照が終わってから解放待ちを回収する。まだ利用者が所有する番号は返却漏れとして扱う。
	dxCommon_->WaitForGpuIdle();
	CollectGarbage();
	if (allocatedCount_ != 0) { throw std::logic_error("SRV descriptors were not returned before Finalize"); }
	descriptorHeap_.Reset();
	states_.clear();
	freeIndices_ = {};
	pending_ = {};
	descriptorSize_ = 0;
	dxCommon_ = nullptr;
}

void SrvDescriptorManager::RequireInitialized() const {
	if (dxCommon_ == nullptr || descriptorHeap_ == nullptr) {
		throw std::logic_error("SrvDescriptorManager is not initialized");
	}
}

bool SrvDescriptorManager::IsAllocated(uint32_t index) const {
	// 状態確認用。範囲外や解放待ちはfalseを返し、確保中の番号と区別する。
	return dxCommon_ != nullptr && index < states_.size() && states_[index] == State::Allocated;
}

void SrvDescriptorManager::ValidateAllocated(uint32_t index) const {
	// FreeとPendingはどちらも利用不可。未確保の参照や二重解放をここで検出する。
	RequireInitialized();
	if (index >= states_.size()) { throw std::out_of_range("SRV index is outside the heap"); }
	if (states_[index] != State::Allocated) { throw std::logic_error("SRV index is not allocated"); }
}

void SrvDescriptorManager::CollectGarbage() {
	RequireInitialized();
	// 解放待ちはフェンス値の順に並ぶ。GPUが到達した値までを先頭から回収する。
	const uint64_t completed = dxCommon_->GetCompletedFenceValue();
	while (!pending_.empty() && pending_.front().fenceValue <= completed) {
		const uint32_t index = pending_.front().index;
		freeIndices_.push(index);
		states_[index] = State::Free;
		pending_.pop();
	}
}

bool SrvDescriptorManager::CanAllocate() {
	// 回収前の空き数だけでは、GPU完了済みの番号を見落とす。番号は取り出さず空きだけを調べる。
	CollectGarbage();
	return !freeIndices_.empty();
}

uint32_t SrvDescriptorManager::Allocate() {
	CollectGarbage();
	// 満杯でも既存のSRVを上書きしない。番号が確保できたときだけ、状態と使用数を更新する。
	if (freeIndices_.empty()) { throw std::runtime_error("SRV descriptor heap is full"); }
	const uint32_t index = freeIndices_.front();
	freeIndices_.pop();
	states_[index] = State::Allocated;
	++allocatedCount_;
	return index;
}

void SrvDescriptorManager::Free(uint32_t index) {
	ValidateAllocated(index);
	// 記録中のコマンドはまだ送信されていない。直前の完了フェンスだけでは再利用を判定しない。
	// 記録中なら次回送信の完了を待つ。記録外で既に完了していれば、直後の回収処理で空きへ戻る。
	pending_.push({ index, dxCommon_->GetRetirementFenceValue() });
	states_[index] = State::Pending;
	--allocatedCount_;
	CollectGarbage();
}

D3D12_CPU_DESCRIPTOR_HANDLE SrvDescriptorManager::GetCpuHandle(uint32_t index) const {
	ValidateAllocated(index);
	// CPU側のヒープ先頭から、番号分だけ進めた位置。SRVを作成する際の書き込み先になる。
	auto handle = descriptorHeap_->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(descriptorSize_) * index;
	return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE SrvDescriptorManager::GetGpuHandle(uint32_t index) const {
	ValidateAllocated(index);
	// GPU側の先頭から同じ番号分だけ進める。描画時のディスクリプタテーブルにはこちらを渡す。
	auto handle = descriptorHeap_->GetGPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<UINT64>(descriptorSize_) * index;
	return handle;
}

uint32_t SrvDescriptorManager::GetIndexFromHandles(
	D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE gpu) const {
	RequireInitialized();
	// ImGuiの解放コールバックで受け取ったハンドルの組を、元のスロット番号へ戻す。
	const auto cpuStart = descriptorHeap_->GetCPUDescriptorHandleForHeapStart().ptr;
	const auto gpuStart = descriptorHeap_->GetGPUDescriptorHandleForHeapStart().ptr;
	if (cpu.ptr < cpuStart || gpu.ptr < gpuStart) { throw std::out_of_range("SRV handle is outside the heap"); }
	const auto cpuOffset = cpu.ptr - cpuStart;
	const auto gpuOffset = gpu.ptr - gpuStart;
	// 端数があればスロットの途中を指している。両方とも同じ範囲内のスロットを指すことを確認する。
	if (cpuOffset % descriptorSize_ != 0 || gpuOffset % descriptorSize_ != 0 ||
		cpuOffset / descriptorSize_ != gpuOffset / descriptorSize_ ||
		cpuOffset / descriptorSize_ >= states_.size()) {
		throw std::invalid_argument("SRV handles do not identify the same descriptor");
	}
	const uint32_t index = static_cast<uint32_t>(cpuOffset / descriptorSize_);
	ValidateAllocated(index);
	return index;
}

void SrvDescriptorManager::CreateTexture2DSrv(
	uint32_t index, ID3D12Resource* resource, DXGI_FORMAT format, UINT mipLevels) {
	ValidateAllocated(index);
	// 通常の2D画像専用。配列やマルチサンプル用には別のViewDimensionが必要。
	if (resource == nullptr || resource->GetDesc().Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
		resource->GetDesc().DepthOrArraySize != 1 || resource->GetDesc().SampleDesc.Count != 1 ||
		format == DXGI_FORMAT_UNKNOWN || mipLevels == 0 || mipLevels > resource->GetDesc().MipLevels) {
		throw std::invalid_argument("Invalid 2D texture SRV");
	}
	// 既に作成された画像の指定Mip範囲を公開する。ここでは画像の作成・転送や所有権の移動は行わない。
	D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
	desc.Format = format;
	desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	desc.Texture2D.MipLevels = mipLevels;
	dxCommon_->GetDevice()->CreateShaderResourceView(resource, &desc, GetCpuHandle(index));
}

void SrvDescriptorManager::CreateStructuredBufferSrv(
	uint32_t index, ID3D12Resource* resource, UINT elements, UINT stride) {
	ValidateAllocated(index);
	// 要素のバイト幅と個数がバッファに収まることを確認する。積は64bitで計算して桁あふれを避ける。
	if (resource == nullptr || resource->GetDesc().Dimension != D3D12_RESOURCE_DIMENSION_BUFFER ||
		elements == 0 || stride == 0 || stride % 4 != 0 ||
		stride > D3D12_REQ_MULTI_ELEMENT_STRUCTURE_SIZE_IN_BYTES ||
		static_cast<UINT64>(elements) * stride > resource->GetDesc().Width) {
		throw std::invalid_argument("Invalid structured buffer SRV");
	}
	D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
	// StructuredBufferは画像形式ではなく、要素のサイズ（stride）でデータの区切りを決める。
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
	desc.Buffer.NumElements = elements;
	desc.Buffer.StructureByteStride = stride;
	dxCommon_->GetDevice()->CreateShaderResourceView(resource, &desc, GetCpuHandle(index));
}

void SrvDescriptorManager::BindHeap() {
	CollectGarbage();
	// BeginFrameでコマンドリストをリセットした後、各描画がGPUハンドルを渡す前にヒープを設定する。
	if (!dxCommon_->IsFrameInProgress()) { throw std::logic_error("BeginFrame must precede BindHeap"); }
	ID3D12DescriptorHeap* heaps[] = { descriptorHeap_.Get() };
	dxCommon_->GetCommandList()->SetDescriptorHeaps(1, heaps);
}

void SrvDescriptorManager::SetGraphicsRootDescriptorTable(UINT rootParameterIndex, uint32_t index) {
	if (dxCommon_ == nullptr || !dxCommon_->IsFrameInProgress()) {
		throw std::logic_error("No frame is being recorded");
	}
	// rootParameterIndexはルートシグネチャ上の設定先。ヒープ内のSRV番号とは別。
	dxCommon_->GetCommandList()->SetGraphicsRootDescriptorTable(rootParameterIndex, GetGpuHandle(index));
}
