#include "Object3dRenderer.h"

#include <cassert>

#include "DirectXCommon.h"
#include "Logger.h"
#include "ShaderCompiler.h"

void Object3dRenderer::Initialize(DirectXCommon* dxCommon, ShaderCompiler* shaderCompiler, Logger* logger) {
    // 配置やモデル数が増えても、共通のルートシグネチャ・Shader・PSOは作り直さない。
    assert(dxCommon != nullptr && shaderCompiler != nullptr && logger != nullptr);
    assert(dxCommon_ == nullptr);
    dxCommon_ = dxCommon;
    shaderCompiler_ = shaderCompiler;
    logger_ = logger;
    CreatePipelineStates();
    logger_->Log("Object3dRenderer initialized: 1 root signature, 2 pipeline states");
}

void Object3dRenderer::Finalize() {
    // 個々のObject3d/Modelより後、借用サービスより前に、所有するGPU描画設定を解放する。
    for (auto& pipeline : pipelineStates_) { pipeline.Reset(); }
    pixelShaderBlob_.Reset();
    vertexShaderBlob_.Reset();
    rootSignature_.Reset();
    errorBlob_.Reset();
    signatureBlob_.Reset();
    logger_ = nullptr;
    shaderCompiler_ = nullptr;
    dxCommon_ = nullptr;
    activeBlend_ = true;
}

void Object3dRenderer::BeginDraw(bool enableBlend) {
    // 前のRendererの設定を引き継がないよう、描画群の先頭では必ず一式を設定する。
    assert(dxCommon_ != nullptr);
    ID3D12GraphicsCommandList* commands = dxCommon_->GetCommandList();
    commands->SetGraphicsRootSignature(rootSignature_.Get());
    commands->SetPipelineState(pipelineStates_[enableBlend ? 1 : 0].Get());
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    activeBlend_ = enableBlend;
}

void Object3dRenderer::SetBlendEnabled(bool enableBlend) {
    assert(dxCommon_ != nullptr);
    // BeginDraw以降、他のRendererが介在していない描画群の中だけで使う状態キャッシュ。
    if (activeBlend_ != enableBlend) {
        dxCommon_->GetCommandList()->SetPipelineState(pipelineStates_[enableBlend ? 1 : 0].Get());
        activeBlend_ = enableBlend;
    }
}

void Object3dRenderer::CreatePipelineStates() {
    // ルートシグネチャとShaderはPSO間でも共用し、同じHLSLを繰り返しコンパイルしない。
    CreateRootSignature();
    vertexShaderBlob_ = shaderCompiler_->Compile(L"resources/shaders/Object3D.VS.hlsl", L"vs_6_0");
    pixelShaderBlob_ = shaderCompiler_->Compile(L"resources/shaders/Object3D.PS.hlsl", L"ps_6_0");
    CreatePipelineState(false);
    CreatePipelineState(true);
}

void Object3dRenderer::CreateRootSignature() {
	// t0にはモデルのマテリアルが選んだ画像1枚を渡す。
	D3D12_DESCRIPTOR_RANGE descriptorRange{};
	descriptorRange.BaseShaderRegister = 0;
	descriptorRange.NumDescriptors = 1;
	descriptorRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	descriptorRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	// 配列番号はDraw側のRootParameter番号。b0等のShaderRegister番号とは別物。
	// 0=PS b0:Material、1=VS b0:行列、2=PS t0:画像、3=PS b1:平行光源。
	D3D12_ROOT_PARAMETER rootParameters[4] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[0].Descriptor.ShaderRegister = 0;
	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	rootParameters[1].Descriptor.ShaderRegister = 0;
	rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[2].DescriptorTable.pDescriptorRanges = &descriptorRange;
	rootParameters[2].DescriptorTable.NumDescriptorRanges = 1;
	rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[3].Descriptor.ShaderRegister = 1;

	// s0は固定の線形補間サンプラー。UV変換で範囲を超えた部分は繰り返し表示する。
	D3D12_STATIC_SAMPLER_DESC staticSampler{};
	staticSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	staticSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	staticSampler.MaxLOD = D3D12_FLOAT32_MAX;
	staticSampler.ShaderRegister = 0;
	staticSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
	rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	rootSignatureDesc.pParameters = rootParameters;
	rootSignatureDesc.NumParameters = _countof(rootParameters);
	rootSignatureDesc.pStaticSamplers = &staticSampler;
	rootSignatureDesc.NumStaticSamplers = 1;

	// CPU上の設定をGPUオブジェクト生成用の形式へ変換し、失敗時には詳細をログへ残す。
	HRESULT hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signatureBlob_, &errorBlob_);
	if (FAILED(hr)) {
		logger_->Log(reinterpret_cast<char*>(errorBlob_->GetBufferPointer()));
		assert(false);
	}
	hr = dxCommon_->GetDevice()->CreateRootSignature(0, signatureBlob_->GetBufferPointer(), signatureBlob_->GetBufferSize(), IID_PPV_ARGS(&rootSignature_));
	assert(SUCCEEDED(hr));
}

void Object3dRenderer::CreatePipelineState(bool enableBlend) {
	// VertexDataのメモリ上の並び（位置・UV・法線）に入力レイアウトを合わせる。
	D3D12_INPUT_ELEMENT_DESC inputElements[3] = {};
	inputElements[0] = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
	inputElements[1] = { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
	inputElements[2] = { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
	D3D12_INPUT_LAYOUT_DESC inputLayout{ inputElements, _countof(inputElements) };

	// ブロックのような不透明モデルはブレンドを無効にする。
	// 有効時のRGBは「描画色×alpha + 描画先の色」の加算合成で、通常のアルファ合成とは異なる。
	D3D12_BLEND_DESC blendDesc{};
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	blendDesc.RenderTarget[0].BlendEnable = enableBlend ? TRUE : FALSE;
	blendDesc.RenderTarget[0].SrcBlend = enableBlend ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_ONE;
	blendDesc.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].DestBlend = enableBlend ? D3D12_BLEND_ONE : D3D12_BLEND_ZERO;
	blendDesc.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
	blendDesc.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;

	// 3Dの通常メッシュは裏面を描かず、ポリゴン内部を塗りつぶす。
	D3D12_RASTERIZER_DESC rasterizerDesc{};
	rasterizerDesc.CullMode = D3D12_CULL_MODE_BACK;
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;


	D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc{};
	pipelineDesc.pRootSignature = rootSignature_.Get();
	pipelineDesc.InputLayout = inputLayout;
	pipelineDesc.VS = { vertexShaderBlob_->GetBufferPointer(), vertexShaderBlob_->GetBufferSize() };
	pipelineDesc.PS = { pixelShaderBlob_->GetBufferPointer(), pixelShaderBlob_->GetBufferSize() };
	pipelineDesc.BlendState = blendDesc;
	pipelineDesc.RasterizerState = rasterizerDesc;
	pipelineDesc.NumRenderTargets = 1;
	pipelineDesc.RTVFormats[0] = dxCommon_->GetRenderTargetFormat();
	pipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	pipelineDesc.SampleDesc.Count = 1;
	pipelineDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	// Z値の小さい面を優先し、深度を書き込む。この深度規則は両PSOで共通。
	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
	depthStencilDesc.DepthEnable = true;
	depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	pipelineDesc.DepthStencilState = depthStencilDesc;
	pipelineDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	// ブレンド指定と配列番号の対応を、BeginDraw/SetBlendEnabledと一致させる。
	const HRESULT hr = dxCommon_->GetDevice()->CreateGraphicsPipelineState(&pipelineDesc, IID_PPV_ARGS(&pipelineStates_[enableBlend ? 1 : 0]));
	assert(SUCCEEDED(hr));
}
