#pragma once

#include <d3d12.h>
#include <wrl.h>

class DirectXCommon;
class ShaderCompiler;

// 全Spriteで共有する描画ルールを所有する。頂点・座標・色は各Spriteが持つ。
class SpriteRenderer {
public:
    // GPUリソースを複製して所有関係を曖昧にしないよう、共有Rendererのコピーは禁止する。
    SpriteRenderer() = default;
    SpriteRenderer(const SpriteRenderer&) = delete;
    SpriteRenderer& operator=(const SpriteRenderer&) = delete;

    // 描画基盤は借用し、ルートシグネチャとPSOを一度だけ作成する。
    void Initialize(DirectXCommon* dxCommon, ShaderCompiler* shaderCompiler);
    // 全Spriteの終了とGPU完了の後に呼ぶ。借用したDirectXCommonは破棄しない。
    void Finalize();

    // BeginFrameの後、連続して描くSprite群の直前に一度呼ぶ。
    // 途中で3DやImGuiを描いた場合は、次のSprite群の前に再設定する。
    void BeginDraw() const;

    // Spriteが個別バッファを作成・描画するための借用先を返す。
    DirectXCommon* GetDirectXCommon() const { return dxCommon_; }

private:
    void CreateRootSignature(); // Material・行列・テクスチャをシェーダーへ渡す配置を定義。
    void CreatePipelineState(ShaderCompiler* shaderCompiler); // 2D用のシェーダーと描画規則を確定。

    DirectXCommon* dxCommon_ = nullptr; // GameApplicationが所有。ここではdeleteしない。
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_; // 全Sprite共通のバインド規約。
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_; // アルファ合成・深度無効の2D用PSO。
};
