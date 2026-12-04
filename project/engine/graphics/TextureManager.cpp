#include "TextureManager.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <utility>

#include "ConvertString.h"
#include "DirectXCommon.h"
#include "DirectXResource.h"
#include "externals/DirectXTex/d3dx12.h"

TextureManager* TextureManager::instance_ = nullptr;

TextureManager* TextureManager::GetInstance() {
    if (instance_ == nullptr) { instance_ = new TextureManager(); }
    return instance_;
}

void TextureManager::Initialize(DirectXCommon* dxCommon) {
    if (dxCommon == nullptr || dxCommon_ != nullptr) {
        throw std::logic_error("TextureManager needs an initialized DirectXCommon and only one Initialize call");
    }
    textureDatas_.reserve(DirectXCommon::kMaxSRVCount);
    dxCommon_ = dxCommon;
}

void TextureManager::Finalize() {
    delete instance_;
    instance_ = nullptr;
}

std::string TextureManager::NormalizePath(const std::string& filePath) {
    // ./や区切り文字の違いで同じ画像を二重登録しない。UTF-8の入力もWin32向けに変換する。
    return ConvertString(std::filesystem::absolute(std::filesystem::path(ConvertString(filePath)))
        .lexically_normal().generic_wstring());
}

const TextureManager::TextureData& TextureManager::FindTexture(const std::string& filePath) const {
    return textureDatas_.at(GetTextureIndexByFilePath(filePath));
}

uint32_t TextureManager::GetTextureIndexByFilePath(const std::string& filePath) const {
    const std::string key = NormalizePath(filePath);
    const auto it = std::find_if(textureDatas_.begin(), textureDatas_.end(),
        [&](const TextureData& data) { return data.filePath == key; });
    if (it == textureDatas_.end()) { throw std::out_of_range("Texture is not loaded: " + filePath); }
    return static_cast<uint32_t>(std::distance(textureDatas_.begin(), it));
}

const DirectX::TexMetadata& TextureManager::GetMetadata(const std::string& filePath) const {
    return FindTexture(filePath).metadata;
}

const DirectX::TexMetadata& TextureManager::GetMetadata(uint32_t textureIndex) const {
    return textureDatas_.at(textureIndex).metadata;
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(const std::string& filePath) const {
    return FindTexture(filePath).srvHandleGPU;
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(uint32_t textureIndex) const {
    // atで全構成に範囲チェックを適用。テクスチャ番号をSRV番号へ直接加算しない。
    return textureDatas_.at(textureIndex).srvHandleGPU;
}

const std::string& TextureManager::GetTextureFilePath(uint32_t textureIndex) const {
    return textureDatas_.at(textureIndex).filePath;
}

void TextureManager::LoadTexture(const std::string& filePath) {
    if (dxCommon_ == nullptr) { throw std::logic_error("TextureManager is not initialized"); }
    const std::string key = NormalizePath(filePath);
    const auto it = std::find_if(textureDatas_.begin(), textureDatas_.end(),
        [&](const TextureData& data) { return data.filePath == key; });
    if (it != textureDatas_.end()) { return; }
    if (!dxCommon_->IsResourceUploadInProgress()) {
        throw std::logic_error("BeginResourceUpload must precede loading a new texture");
    }
    if (!std::filesystem::is_regular_file(std::filesystem::path(ConvertString(key)))) {
        throw std::runtime_error("Texture file not found: " + filePath);
    }

    // 既存のWIC・MipMap生成処理を再利用。画像はここで一度だけ読み込む。
    const DirectX::ScratchImage mipImages = DirectXResource::LoadTexture(key);
    TextureData data;
    data.filePath = key;
    data.metadata = mipImages.GetMetadata();
    if (data.metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || data.metadata.arraySize != 1) {
        throw std::runtime_error("TextureManager currently supports non-array 2D textures only");
    }

    // GPU専用のテクスチャをCOPY_DESTで作り、UPLOADヒープから全Mipをコピーする。
    const auto desc = CD3DX12_RESOURCE_DESC::Tex2D(data.metadata.format,
        static_cast<UINT64>(data.metadata.width), static_cast<UINT>(data.metadata.height),
        1, static_cast<UINT16>(data.metadata.mipLevels));
    const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
    ID3D12Device* device = dxCommon_->GetDevice();
    HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&data.resource));
    if (FAILED(hr)) { throw std::runtime_error("Could not create texture resource: " + filePath); }

    std::vector<D3D12_SUBRESOURCE_DATA> subresources;
    hr = DirectX::PrepareUpload(device, mipImages.GetImages(), mipImages.GetImageCount(),
        data.metadata, subresources);
    if (FAILED(hr)) { throw std::runtime_error("Could not prepare texture upload: " + filePath); }
    const UINT count = static_cast<UINT>(subresources.size());
    const UINT64 uploadSize = GetRequiredIntermediateSize(data.resource.Get(), 0, count);
    data.intermediateResource = DirectXResource::CreateBufferResource(device, static_cast<size_t>(uploadSize));

    // ImGuiの0番やParticleのSRVと衝突しないよう、配列の添字をSRV番号として使わない。
    const uint32_t srvIndex = dxCommon_->AllocateSrvIndex();
    data.srvHandleCPU = dxCommon_->GetSrvCpuHandle(srvIndex);
    data.srvHandleGPU = dxCommon_->GetSrvGpuHandle(srvIndex);
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = data.metadata.format;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = static_cast<UINT>(data.metadata.mipLevels);
    device->CreateShaderResourceView(data.resource.Get(), &srv, data.srvHandleCPU);

    // GPUコマンドへ参照を記録する前に、所有データを確定させて寿命を保証する。
    textureDatas_.push_back(std::move(data));
    TextureData& texture = textureDatas_.back();
    ID3D12GraphicsCommandList* commands = dxCommon_->GetCommandList();
    if (UpdateSubresources(commands, texture.resource.Get(), texture.intermediateResource.Get(),
        0, 0, count, subresources.data()) == 0) {
        throw std::runtime_error("Could not record texture upload: " + filePath);
    }
    const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(texture.resource.Get(),
        D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    commands->ResourceBarrier(1, &barrier);
}

void TextureManager::ReleaseIntermediateResources() {
    if (dxCommon_ == nullptr || dxCommon_->IsResourceUploadInProgress()) {
        throw std::logic_error("ExecuteResourceUpload must complete before releasing upload buffers");
    }
    for (TextureData& data : textureDatas_) { data.intermediateResource.Reset(); }
}
