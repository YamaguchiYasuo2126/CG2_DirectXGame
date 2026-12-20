#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <d3d12.h>
#include <wrl.h>
#include "SrvDescriptorManager.h"

#include "externals/DirectXTex/DirectXTex.h"

class DirectXCommon;

// ファイルパス単位でテクスチャを共有する。現在はWICで読める通常の2D画像を対象とする。
class TextureManager {
public:
    // 初回だけ生成する単一インスタンス。使用前にInitializeし、終了時にFinalizeする。
    static TextureManager* GetInstance();
    // DirectXの初期化後に呼ぶ。描画基盤は借用し、このクラスでは破棄しない。
    void Initialize(DirectXCommon* dxCommon, SrvDescriptorManager* srvDescriptors);
    // 全利用者の描画終了・GPU完了後、DirectXの終了前に呼ぶ。インスタンスも解放する。
    static void Finalize();

    // 新規画像の読み込みはBeginResourceUpload～ExecuteResourceUploadの間に行う。
    // 同じパスを読み込み済みなら、リソースもSRVも増やさず何もしない。
    void LoadTexture(const std::string& filePath);
    // 幅・高さ・画像形式・Mip数などを返す。パス版と登録番号版は同じデータを参照する。
    const DirectX::TexMetadata& GetMetadata(const std::string& filePath) const;
    const DirectX::TexMetadata& GetMetadata(uint32_t textureIndex) const;
    // パスから検索して描画用SRVを返す。毎フレームの描画では番号版を使うと検索を省ける。
    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(const std::string& filePath) const;
    // textureDatas_内の要素番号。共有SRVヒープの番号とは異なる。
    uint32_t GetTextureIndexByFilePath(const std::string& filePath) const;
    // 描画コマンドへ渡すGPU側のハンドル。画像データ自体のアドレスではない。
    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(uint32_t textureIndex) const;
    // 登録時に正規化したパスを返す。ImGuiの選択一覧や画像の識別に利用する。
    const std::string& GetTextureFilePath(uint32_t textureIndex) const;
    // 読み込み要求の回数ではなく、重複を除いた登録画像数。
    std::size_t GetTextureCount() const { return textureDatas_.size(); }

    // ExecuteResourceUploadのGPU完了待ちの後に限り、転送バッファをまとめて解放する。
    void ReleaseIntermediateResources();

private:
    // 生成・破棄はGetInstance/Finalizeだけで行い、キャッシュの複製は許可しない。
    TextureManager() = default;
    ~TextureManager() = default;
    TextureManager(const TextureManager&) = delete;
    TextureManager& operator=(const TextureManager&) = delete;

    // 画像1枚のGPUリソースと、それを参照するSRVをまとめて同じ寿命で管理する。
    struct TextureData {
        std::string filePath; // 絶対パスへ正規化した検索キー。
        DirectX::TexMetadata metadata{}; // 切り取り計算に使う元画像寸法、形式、Mip数など。
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // GPU専用のDEFAULTヒープに置く画像本体。
        Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource; // 転送完了まで保持するUPLOADバッファ。
        uint32_t srvIndex = SrvDescriptorManager::kInvalidIndex; // テクスチャ番号とは別の、返却するSRV番号。
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU{}; // CPUがSRVを作成する際の書き込み先。
        D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU{}; // シェーダーからSRVを参照するためのハンドル。
    };

    const TextureData& FindTexture(const std::string& filePath) const; // 未登録パスは例外で検出する。
    static std::string NormalizePath(const std::string& filePath); // UTF-8の絶対パスを検索キーにする。
    static TextureManager* instance_; // Finalizeで解放し、nullptrへ戻す単一インスタンス。
    DirectXCommon* dxCommon_ = nullptr; // デバイスと転送コマンドリストの提供元を借用。
    SrvDescriptorManager* srvDescriptors_ = nullptr; // SRVの確保・生成・返却先を借用する。
    std::vector<TextureData> textureDatas_; // 要素番号が公開テクスチャ番号。途中の要素は削除しない。
};
