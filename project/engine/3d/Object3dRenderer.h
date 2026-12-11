#pragma once

#include <array>
#include <d3d12.h>
#include <dxcapi.h>
#include <wrl.h>

class DirectXCommon;
class ShaderCompiler;
class Logger;

// Object3d共通のルートシグネチャ・シェーダー・PSOを一度だけ作成し、共有する。
class Object3dRenderer {
public:
    // GPUの共有描画状態は1セットだけ所有し、コピーによる二重管理を避ける。
    Object3dRenderer() = default;
    Object3dRenderer(const Object3dRenderer&) = delete;
    Object3dRenderer& operator=(const Object3dRenderer&) = delete;

    // 初期化済みのサービスを借用し、不透明用・加算合成用の2種類のPSOを準備する。
    void Initialize(DirectXCommon* dxCommon, ShaderCompiler* shaderCompiler, Logger* logger);
    // 全Object3dの解放とGPU完了待ちの後、DirectXCommonより先に呼ぶ。
    void Finalize();

    // BeginFrame後、連続したObject3d描画群の直前に呼ぶ。他のRendererを使った後は再設定する。
    void BeginDraw(bool enableBlend = true);
    // 同じ描画群の中で、必要なときだけPSOを切り替える。trueは従来の加算ブレンド。
    void SetBlendEnabled(bool enableBlend);
    // Object3dが配置ごとの定数バッファを作るために参照する。所有権は渡さない。
    DirectXCommon* GetDirectXCommon() const { return dxCommon_; }

private:
    void CreateRootSignature(); // Material・行列・画像・光源のバインド規約を定義する。
    void CreatePipelineStates(); // 共通シェーダーを一度コンパイルし、両方のPSOを作る。
    void CreatePipelineState(bool enableBlend); // false=不透明、true=加算合成のPSOを作成。

    // 借用するサービス。所有・破棄はGameApplication側で行う。
    DirectXCommon* dxCommon_ = nullptr; // デバイスと現在の描画コマンドリストの取得元。
    ShaderCompiler* shaderCompiler_ = nullptr; // HLSLの読み込み・コンパイルを依頼する。
    Logger* logger_ = nullptr; // 初期化結果とルートシグネチャ作成失敗の記録先。
    Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob_; // シリアライズしたルートシグネチャのバイト列。
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob_; // シリアライズ失敗時の診断文字列。
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_; // 全Object3dと両PSOで共有。
    Microsoft::WRL::ComPtr<IDxcBlob> vertexShaderBlob_; // コンパイル済み頂点シェーダー。
    Microsoft::WRL::ComPtr<IDxcBlob> pixelShaderBlob_; // コンパイル済みピクセルシェーダー。
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, 2> pipelineStates_; // [0]不透明、[1]加算合成。
    bool activeBlend_ = true; // BeginDraw以降に適用したPSO。別の描画群には持ち越さない。
};
