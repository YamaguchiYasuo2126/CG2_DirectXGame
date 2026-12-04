#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <d3d12.h>
#include <wrl.h>

#include "externals/DirectXTex/DirectXTex.h"

class DirectXCommon;

// ファイルパス単位でテクスチャを共有する。現在はWICで読める通常の2D画像を対象とする。
class TextureManager {
public:
    static TextureManager* GetInstance();
    // DirectXの初期化後に呼ぶ。描画基盤は借用し、このクラスでは破棄しない。
    void Initialize(DirectXCommon* dxCommon);
    // 全利用者の描画終了・GPU完了後、DirectXの終了前に呼ぶ。インスタンスも解放する。
    static void Finalize();

    // 新規画像の読み込みはBeginResourceUpload～ExecuteResourceUploadの間に行う。
    // 同じパスを読み込み済みなら、リソースもSRVも増やさず何もしない。
    void LoadTexture(const std::string& filePath);
    const DirectX::TexMetadata& GetMetadata(const std::string& filePath) const;
    const DirectX::TexMetadata& GetMetadata(uint32_t textureIndex) const;
    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(const std::string& filePath) const;
    // textureDatas_内の要素番号。共有SRVヒープの番号とは異なる。
    uint32_t GetTextureIndexByFilePath(const std::string& filePath) const;
    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(uint32_t textureIndex) const;
    const std::string& GetTextureFilePath(uint32_t textureIndex) const;
    std::size_t GetTextureCount() const { return textureDatas_.size(); }

    // ExecuteResourceUploadのGPU完了待ちの後に限り、転送バッファをまとめて解放する。
    void ReleaseIntermediateResources();

private:
    TextureManager() = default;
    ~TextureManager() = default;
    TextureManager(const TextureManager&) = delete;
    TextureManager& operator=(const TextureManager&) = delete;

    struct TextureData {
        std::string filePath; // 絶対パスへ正規化した検索キー。
        DirectX::TexMetadata metadata{};
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource;
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU{};
    };

    const TextureData& FindTexture(const std::string& filePath) const;
    static std::string NormalizePath(const std::string& filePath);
    static TextureManager* instance_;
    DirectXCommon* dxCommon_ = nullptr;
    std::vector<TextureData> textureDatas_;
};
