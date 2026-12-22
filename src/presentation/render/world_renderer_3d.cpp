/*
** CrabeLoader
** File description:
** Implements D3D11 scene-pass depth-tested 3D debug line rendering via an
** ID3D11DeviceContext::OMSetRenderTargets hook. Saves and restores all touched pipeline
** states via RAII so the game's rendering state is never disturbed.
**
** Authors: @LucasLhomme
*/

#include "presentation/render/world_renderer_3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <d3dcompiler.h>
#include <string>

#include "shared/logger.hpp"

namespace crabe::presentation {

namespace {

    constexpr int kOMSetRenderTargetsVtableIndex = 33;
    constexpr std::size_t kInitialVertexCapacity = 4096;
    constexpr std::size_t kMaxVertexCapacity = 262144;

    std::atomic<WorldViewProjResolver> g_worldViewProjResolver{nullptr};

    constexpr const char* kWorldLineShaderSource = R"(
cbuffer WorldConstants : register(b0)
{
    row_major float4x4 gViewProj;
    float gAspectX;
    float gInvWidth;
    float gInvHeight;
    float gThicknessPx;
};

struct VSIn
{
    float3 pos : POSITION;
    float4 col : COLOR;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float4 col : COLOR;
};

struct PSIn
{
    float4 pos : SV_POSITION;
    float4 col : COLOR;
};

VSOut VSMain(VSIn input)
{
    VSOut output;
    float4 clip = mul(float4(input.pos, 1.0f), gViewProj);
    clip.x *= gAspectX;
    // DI3's main HDR scene DSV uses reversed-Z (1.0 = near, 0.0 = far, GREATER_EQUAL),
    // while Camera::m_worldToScreen (0x120) outputs standard-Z (0.0 = near, 1.0 = far).
    clip.z = clip.w - clip.z;
    output.pos = clip;
    output.col = input.col;
    return output;
}

// Expands each clip-space segment into a resolution-independent thick screen-space quad
// while preserving exact interpolated hardware clip-space Z/W for true Z-buffer occlusion.
[maxvertexcount(4)]
void GSMain(line VSOut input[2], inout TriangleStream<PSIn> stream)
{
    float4 p0 = input[0].pos;
    float4 p1 = input[1].pos;

    const float kNearW = 0.05f;
    if (p0.w < kNearW && p1.w < kNearW)
        return;

    VSOut a = input[0];
    VSOut b = input[1];
    if (p0.w < kNearW) {
        float t = (kNearW - p0.w) / (p1.w - p0.w);
        a.pos = lerp(p0, p1, t);
        a.col = lerp(input[0].col, input[1].col, t);
    } else if (p1.w < kNearW) {
        float t = (kNearW - p1.w) / (p0.w - p1.w);
        b.pos = lerp(p1, p0, t);
        b.col = lerp(input[1].col, input[0].col, t);
    }

    float2 ndc0 = a.pos.xy / a.pos.w;
    float2 ndc1 = b.pos.xy / b.pos.w;
    float2 dirPx = (ndc1 - ndc0) / float2(2.0f * gInvWidth, 2.0f * gInvHeight);
    float len = length(dirPx);
    if (len < 1e-4f)
        return;

    float2 perpPx = float2(-dirPx.y, dirPx.x) / len;
    float2 offsetNdc = perpPx * (gThicknessPx * 0.5f) * float2(2.0f * gInvWidth, 2.0f * gInvHeight);

    PSIn v;
    v.col = a.col;
    v.pos = float4(a.pos.xy + offsetNdc * a.pos.w, a.pos.z, a.pos.w);
    stream.Append(v);
    v.pos = float4(a.pos.xy - offsetNdc * a.pos.w, a.pos.z, a.pos.w);
    stream.Append(v);
    v.col = b.col;
    v.pos = float4(b.pos.xy + offsetNdc * b.pos.w, b.pos.z, b.pos.w);
    stream.Append(v);
    v.pos = float4(b.pos.xy - offsetNdc * b.pos.w, b.pos.z, b.pos.w);
    stream.Append(v);
    stream.RestartStrip();
}

float4 PSMain(PSIn input) : SV_TARGET
{
    // Convert sRGB vertex color to linear space for the HDR R16G16B16A16_FLOAT scene target.
    float3 linearRgb = pow(max(input.col.rgb, 0.0f), 2.2f);
    return float4(linearRgb, input.col.a);
}
)";

    struct alignas(16) WorldConstants final {
        std::array<float, 16> viewProj{};
        float aspectX = 1.0f;
        float invWidth = 1.0f / 1280.0f;
        float invHeight = 1.0f / 720.0f;
        float thicknessPx = 2.2f;
    };

    bool queryTextureDesc(ID3D11View* view, UINT& outW, UINT& outH, UINT& outSamples,
                          DXGI_FORMAT& outTexFmt, UINT& outBindFlags) noexcept
    {
        if (!view)
            return false;
        Microsoft::WRL::ComPtr<ID3D11Resource> res;
        view->GetResource(&res);
        if (!res)
            return false;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
        if (FAILED(res.As(&tex)) || !tex)
            return false;
        D3D11_TEXTURE2D_DESC desc{};
        tex->GetDesc(&desc);
        outW = desc.Width;
        outH = desc.Height;
        outSamples = desc.SampleDesc.Count;
        outTexFmt = desc.Format;
        outBindFlags = desc.BindFlags;
        return true;
    }

    bool isHdrSceneColorFormat(DXGI_FORMAT fmt) noexcept
    {
        return fmt == DXGI_FORMAT_R16G16B16A16_FLOAT
            || fmt == DXGI_FORMAT_R11G11B10_FLOAT;
    }

    // RAII snapshot of every D3D11 pipeline slot modified by WorldRenderer3D.
    class StateGuard final {
    public:
        explicit StateGuard(ID3D11DeviceContext* ctx) : _ctx(ctx)
        {
            if (!_ctx)
                return;
            _ctx->IAGetInputLayout(&_inputLayout);
            _ctx->IAGetPrimitiveTopology(&_topology);
            _ctx->IAGetVertexBuffers(0, 1, &_vertexBuffer, &_stride, &_offset);
            _ctx->VSGetShader(&_vs, _vsInstances.data(), &_vsInstanceCount);
            _ctx->GSGetShader(&_gs, _gsInstances.data(), &_gsInstanceCount);
            _ctx->PSGetShader(&_ps, _psInstances.data(), &_psInstanceCount);
            _ctx->VSGetConstantBuffers(0, 1, &_vsCb);
            _ctx->GSGetConstantBuffers(0, 1, &_gsCb);
            _ctx->OMGetBlendState(&_blendState, _blendFactor.data(), &_sampleMask);
            _ctx->OMGetDepthStencilState(&_dsState, &_stencilRef);
            _ctx->RSGetState(&_rsState);
            _ctx->RSGetViewports(&_viewportCount, _viewports.data());
            std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> rtvRaw{};
            ID3D11DepthStencilView* dsvRaw = nullptr;
            _ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvRaw.data(), &dsvRaw);
            for (std::size_t i = 0; i < rtvRaw.size(); ++i)
                _rtvs[i].Attach(rtvRaw[i]);
            _dsv.Attach(dsvRaw);
        }

        ~StateGuard()
        {
            if (!_ctx)
                return;
            _ctx->IASetInputLayout(_inputLayout.Get());
            _ctx->IASetPrimitiveTopology(_topology);
            ID3D11Buffer* vb = _vertexBuffer.Get();
            _ctx->IASetVertexBuffers(0, 1, &vb, &_stride, &_offset);
            _ctx->VSSetShader(_vs.Get(), _vsInstances.data(), _vsInstanceCount);
            _ctx->GSSetShader(_gs.Get(), _gsInstances.data(), _gsInstanceCount);
            _ctx->PSSetShader(_ps.Get(), _psInstances.data(), _psInstanceCount);
            ID3D11Buffer* cb = _vsCb.Get();
            _ctx->VSSetConstantBuffers(0, 1, &cb);
            ID3D11Buffer* gsCb = _gsCb.Get();
            _ctx->GSSetConstantBuffers(0, 1, &gsCb);
            _ctx->OMSetBlendState(_blendState.Get(), _blendFactor.data(), _sampleMask);
            _ctx->OMSetDepthStencilState(_dsState.Get(), _stencilRef);
            _ctx->RSSetState(_rsState.Get());
            if (_viewportCount > 0)
                _ctx->RSSetViewports(_viewportCount, _viewports.data());
            std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> rtvRaw{};
            for (std::size_t i = 0; i < rtvRaw.size(); ++i)
                rtvRaw[i] = _rtvs[i].Get();
            _ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvRaw.data(), _dsv.Get());

            for (UINT i = 0; i < _vsInstanceCount && i < _vsInstances.size(); ++i)
                if (_vsInstances[i]) _vsInstances[i]->Release();
            for (UINT i = 0; i < _gsInstanceCount && i < _gsInstances.size(); ++i)
                if (_gsInstances[i]) _gsInstances[i]->Release();
            for (UINT i = 0; i < _psInstanceCount && i < _psInstances.size(); ++i)
                if (_psInstances[i]) _psInstances[i]->Release();
        }

        StateGuard(const StateGuard&) = delete;
        StateGuard& operator=(const StateGuard&) = delete;

    private:
        ID3D11DeviceContext* _ctx = nullptr;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> _inputLayout;
        D3D11_PRIMITIVE_TOPOLOGY _topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        Microsoft::WRL::ComPtr<ID3D11Buffer> _vertexBuffer;
        UINT _stride = 0;
        UINT _offset = 0;
        Microsoft::WRL::ComPtr<ID3D11VertexShader> _vs;
        Microsoft::WRL::ComPtr<ID3D11GeometryShader> _gs;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> _ps;
        std::array<ID3D11ClassInstance*, 16> _vsInstances{};
        UINT _vsInstanceCount = 16;
        std::array<ID3D11ClassInstance*, 16> _gsInstances{};
        UINT _gsInstanceCount = 16;
        std::array<ID3D11ClassInstance*, 16> _psInstances{};
        UINT _psInstanceCount = 16;
        Microsoft::WRL::ComPtr<ID3D11Buffer> _vsCb;
        Microsoft::WRL::ComPtr<ID3D11Buffer> _gsCb;
        Microsoft::WRL::ComPtr<ID3D11BlendState> _blendState;
        std::array<float, 4> _blendFactor{};
        UINT _sampleMask = 0xFFFFFFFFu;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> _dsState;
        UINT _stencilRef = 0;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> _rsState;
        UINT _viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
        std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> _viewports{};
        std::array<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> _rtvs{};
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> _dsv;
    };

} // namespace

WorldRenderer3D& WorldRenderer3D::get()
{
    static WorldRenderer3D instance;
    return instance;
}

void WorldRenderer3D::setViewProjResolver(WorldViewProjResolver resolver)
{
    g_worldViewProjResolver.store(resolver, std::memory_order_release);
}

void WorldRenderer3D::submitLines(std::vector<WorldLineSegment3D> lines)
{
    std::lock_guard<std::mutex> lock(_batchMutex);
    _pendingLines = std::move(lines);
}

bool WorldRenderer3D::isScenePassActive() const noexcept
{
    if (!_attached)
        return false;
    const std::uint64_t frame = _frameIndex.load(std::memory_order_relaxed);
    const std::uint64_t lastDraw = _lastSceneDrawFrame.load(std::memory_order_relaxed);
    return lastDraw > 0 && frame >= lastDraw && (frame - lastDraw) <= 2;
}

void WorldRenderer3D::onPresent()
{
    _frameIndex.fetch_add(1, std::memory_order_relaxed);
    _drawnThisFrame = false;
    _inScenePass = false;
    _lastSceneRtv.Reset();
    _lastSceneDsv.Reset();
    _traceCallIndex = 0;

    const std::uint32_t rem = _traceFramesRemaining.load(std::memory_order_relaxed);
    if (rem > 0)
        _traceFramesRemaining.store(rem - 1, std::memory_order_relaxed);
}

void WorldRenderer3D::requestPassTrace(std::uint32_t frameCount) noexcept
{
    _traceFramesRemaining.store(frameCount, std::memory_order_relaxed);
}

void WorldRenderer3D::onResize(UINT backBufferWidth, UINT backBufferHeight) noexcept
{
    _backBufferWidth.store(backBufferWidth, std::memory_order_relaxed);
    _backBufferHeight.store(backBufferHeight, std::memory_order_relaxed);
    _lastSceneRtv.Reset();
    _lastSceneDsv.Reset();
    _inScenePass = false;
}

bool WorldRenderer3D::createPipeline(ID3D11Device* device)
{
    auto& logger = crabe::shared::Logger::getInstance();

    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> gsBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3DCompile(kWorldLineShaderSource, std::strlen(kWorldLineShaderSource),
                            "CrabeWorldLine3D.hlsl", nullptr, nullptr,
                            "VSMain", "vs_4_0", 0, 0, &vsBlob, &errorBlob);
    if (FAILED(hr)) {
        logger.error("WorldRenderer3D: VS compile failed (0x{:X}): {}",
                     static_cast<uint32_t>(hr),
                     errorBlob ? static_cast<const char*>(errorBlob->GetBufferPointer()) : "unknown");
        return false;
    }

    errorBlob.Reset();
    hr = D3DCompile(kWorldLineShaderSource, std::strlen(kWorldLineShaderSource),
                    "CrabeWorldLine3D.hlsl", nullptr, nullptr,
                    "GSMain", "gs_4_0", 0, 0, &gsBlob, &errorBlob);
    if (FAILED(hr)) {
        logger.error("WorldRenderer3D: GS compile failed (0x{:X}): {}",
                     static_cast<uint32_t>(hr),
                     errorBlob ? static_cast<const char*>(errorBlob->GetBufferPointer()) : "unknown");
        return false;
    }

    errorBlob.Reset();
    hr = D3DCompile(kWorldLineShaderSource, std::strlen(kWorldLineShaderSource),
                    "CrabeWorldLine3D.hlsl", nullptr, nullptr,
                    "PSMain", "ps_4_0", 0, 0, &psBlob, &errorBlob);
    if (FAILED(hr)) {
        logger.error("WorldRenderer3D: PS compile failed (0x{:X}): {}",
                     static_cast<uint32_t>(hr),
                     errorBlob ? static_cast<const char*>(errorBlob->GetBufferPointer()) : "unknown");
        return false;
    }

    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &_vertexShader))
        || FAILED(device->CreateGeometryShader(gsBlob->GetBufferPointer(), gsBlob->GetBufferSize(), nullptr, &_geometryShader))
        || FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &_pixelShader))) {
        logger.error("WorldRenderer3D: failed to create shader objects.");
        return false;
    }

    static constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> kLayout = {{
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    }};
    if (FAILED(device->CreateInputLayout(kLayout.data(), static_cast<UINT>(kLayout.size()),
                                         vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
                                         &_inputLayout))) {
        logger.error("WorldRenderer3D: failed to create input layout.");
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(WorldConstants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbDesc, nullptr, &_constantBuffer))) {
        logger.error("WorldRenderer3D: failed to create constant buffer.");
        return false;
    }

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = TRUE;
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&blendDesc, &_blendState))) {
        logger.error("WorldRenderer3D: failed to create blend state.");
        return false;
    }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    rsDesc.DepthClipEnable = TRUE;
    rsDesc.AntialiasedLineEnable = TRUE;
    rsDesc.MultisampleEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rsDesc, &_rasterState))) {
        logger.error("WorldRenderer3D: failed to create rasterizer state.");
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = TRUE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    dsDesc.StencilEnable = FALSE;
    if (FAILED(device->CreateDepthStencilState(&dsDesc, &_depthStateLessEq))) {
        logger.error("WorldRenderer3D: failed to create LESS_EQUAL depth state.");
        return false;
    }

    dsDesc.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    if (FAILED(device->CreateDepthStencilState(&dsDesc, &_depthStateGreaterEq))) {
        logger.error("WorldRenderer3D: failed to create GREATER_EQUAL depth state.");
        return false;
    }

    return ensureVertexBuffer(device, kInitialVertexCapacity);
}

bool WorldRenderer3D::ensureVertexBuffer(ID3D11Device* device, std::size_t vertexCount)
{
    const std::size_t clamped = std::min(vertexCount, kMaxVertexCapacity);
    if (_vertexBuffer && clamped <= _vertexCapacity)
        return true;

    const std::size_t nextCapacity = std::max(clamped, std::min(_vertexCapacity * 2, kMaxVertexCapacity));
    D3D11_BUFFER_DESC vbDesc{};
    vbDesc.ByteWidth = static_cast<UINT>(nextCapacity * sizeof(WorldVertex3D));
    vbDesc.Usage = D3D11_USAGE_DYNAMIC;
    vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device->CreateBuffer(&vbDesc, nullptr, &buffer)))
        return false;

    _vertexBuffer = std::move(buffer);
    _vertexCapacity = nextCapacity;
    return true;
}

bool WorldRenderer3D::attach(ID3D11Device* device, ID3D11DeviceContext* context,
                             UINT backBufferWidth, UINT backBufferHeight)
{
    if (_attached || !device || !context)
        return _attached;

    _device = device;
    _context = context;
    _backBufferWidth.store(backBufferWidth, std::memory_order_relaxed);
    _backBufferHeight.store(backBufferHeight, std::memory_order_relaxed);
    _lastSceneRtv.Reset();
    _lastSceneDsv.Reset();
    _inScenePass = false;

    if (!createPipeline(device)) {
        detach();
        return false;
    }

    void** vtable = *reinterpret_cast<void***>(context);
    const auto target = reinterpret_cast<std::uintptr_t>(vtable[kOMSetRenderTargetsVtableIndex]);
    if (!_hookOMSetRenderTargets.installLogged(
            target,
            reinterpret_cast<void*>(&WorldRenderer3D::hkOMSetRenderTargets),
            "WorldRenderer3D", "ID3D11DeviceContext::OMSetRenderTargets")) {
        detach();
        return false;
    }

    _attached = true;
    crabe::shared::Logger::getInstance().info(
        "WorldRenderer3D: attached to scene render pass ({}x{}).", backBufferWidth, backBufferHeight);
    return true;
}

void WorldRenderer3D::detach()
{
    _hookOMSetRenderTargets.remove();
    _attached = false;
    _inDraw = false;
    _inScenePass = false;
    _lastSceneRtv.Reset();
    _lastSceneDsv.Reset();
    _vertexBuffer.Reset();
    _vertexCapacity = 0;
    _constantBuffer.Reset();
    _inputLayout.Reset();
    _vertexShader.Reset();
    _geometryShader.Reset();
    _pixelShader.Reset();
    _blendState.Reset();
    _rasterState.Reset();
    _depthStateLessEq.Reset();
    _depthStateGreaterEq.Reset();
    _device = nullptr;
    _context = nullptr;
}

void WorldRenderer3D::traceTransition(ID3D11DeviceContext* context,
                                      UINT numViews,
                                      ID3D11RenderTargetView* const* renderTargetViews,
                                      ID3D11DepthStencilView* depthStencilView)
{
    UINT rtvW = 0, rtvH = 0, rtvS = 0, rtvBind = 0;
    DXGI_FORMAT rtvTexFmt = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT rtvViewFmt = DXGI_FORMAT_UNKNOWN;
    if (numViews > 0 && renderTargetViews && renderTargetViews[0]) {
        D3D11_RENDER_TARGET_VIEW_DESC rd{};
        renderTargetViews[0]->GetDesc(&rd);
        rtvViewFmt = rd.Format;
        queryTextureDesc(renderTargetViews[0], rtvW, rtvH, rtvS, rtvTexFmt, rtvBind);
    }

    UINT dsvW = 0, dsvH = 0, dsvS = 0, dsvBind = 0;
    DXGI_FORMAT dsvTexFmt = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT dsvViewFmt = DXGI_FORMAT_UNKNOWN;
    if (depthStencilView) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dd{};
        depthStencilView->GetDesc(&dd);
        dsvViewFmt = dd.Format;
        queryTextureDesc(depthStencilView, dsvW, dsvH, dsvS, dsvTexFmt, dsvBind);
    }

    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> ds;
    UINT ref = 0;
    context->OMGetDepthStencilState(&ds, &ref);
    int depthEnable = -1, depthFunc = -1;
    if (ds) {
        D3D11_DEPTH_STENCIL_DESC dsd{};
        ds->GetDesc(&dsd);
        depthEnable = dsd.DepthEnable ? 1 : 0;
        depthFunc = static_cast<int>(dsd.DepthFunc);
    }

    if (_traceCallIndex < 160) {
        crabe::shared::Logger::getInstance().info(
            "WorldRenderer3D[TRACE f={} #{}] nRTV={} rtv=({}x{} s{} vf={} tf={} b=0x{:X}) dsv=({}x{} s{} vf={} tf={} b=0x{:X}) ds=(en={} fn={})",
            _frameIndex.load(std::memory_order_relaxed),
            _traceCallIndex,
            numViews,
            rtvW, rtvH, rtvS, static_cast<int>(rtvViewFmt), static_cast<int>(rtvTexFmt), rtvBind,
            dsvW, dsvH, dsvS, static_cast<int>(dsvViewFmt), static_cast<int>(dsvTexFmt), dsvBind,
            depthEnable, depthFunc);
    }
    ++_traceCallIndex;
}

void WorldRenderer3D::drawPendingIntoCurrentPass(ID3D11DeviceContext* context,
                                                 ID3D11RenderTargetView* targetRtv,
                                                 ID3D11DepthStencilView* targetDsv,
                                                 UINT width,
                                                 UINT height,
                                                 D3D11_COMPARISON_FUNC sceneDepthFunc)
{
    if (!targetRtv || !targetDsv || width == 0 || height == 0)
        return;

    const WorldViewProjResolver resolver = g_worldViewProjResolver.load(std::memory_order_acquire);
    if (!resolver)
        return;

    {
        std::lock_guard<std::mutex> lock(_batchMutex);
        _renderLines = _pendingLines;
    }
    if (_renderLines.empty())
        return;

    WorldViewProjMatrix vp{};
    if (!resolver(0, vp))
        return;
    for (float v : vp) {
        if (!std::isfinite(v))
            return;
    }

    const std::size_t maxVerts = std::min(_renderLines.size() * 2, kMaxVertexCapacity);
    if (!ensureVertexBuffer(_device, maxVerts))
        return;

    _inDraw = true;
    {
        StateGuard guard(context);

        D3D11_MAPPED_SUBRESOURCE mappedVb{};
        if (FAILED(context->Map(_vertexBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedVb))) {
            _inDraw = false;
            return;
        }
        auto* outVerts = static_cast<WorldVertex3D*>(mappedVb.pData);
        const std::size_t segCount = maxVerts / 2;
        for (std::size_t i = 0; i < segCount; ++i) {
            outVerts[i * 2] = _renderLines[i].a;
            outVerts[i * 2 + 1] = _renderLines[i].b;
        }
        context->Unmap(_vertexBuffer.Get(), 0);

        D3D11_MAPPED_SUBRESOURCE mappedCb{};
        if (FAILED(context->Map(_constantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedCb))) {
            _inDraw = false;
            return;
        }
        auto* cb = static_cast<WorldConstants*>(mappedCb.pData);
        cb->viewProj = vp;
        cb->aspectX = static_cast<float>(height) / static_cast<float>(width);
        cb->invWidth = 1.0f / static_cast<float>(width);
        cb->invHeight = 1.0f / static_cast<float>(height);
        cb->thicknessPx = std::clamp(static_cast<float>(height) / 400.0f, 2.2f, 4.0f);
        context->Unmap(_constantBuffer.Get(), 0);

        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;

        ID3D11RenderTargetView* rtv = targetRtv;
        context->OMSetRenderTargets(1, &rtv, targetDsv);
        context->RSSetViewports(1, &viewport);
        context->RSSetState(_rasterState.Get());
        const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        context->OMSetBlendState(_blendState.Get(), blendFactor, 0xFFFFFFFFu);

        // Live-verified on DI3 (TBX_Onboard): the scene D32_FLOAT_S8X24_UINT depth buffer
        // is reversed-Z (1.0 = near, 0.0 = far, GREATER_EQUAL matching pass #39 ds=(en=1 fn=7)).
        // VSMain flips Camera::m_worldToScreen's standard-Z into reversed-Z (clip.w - clip.z).
        (void)sceneDepthFunc;
        context->OMSetDepthStencilState(_depthStateGreaterEq.Get(), 0);

        static std::atomic<bool> loggedFirstDraw{false};
        if (!loggedFirstDraw.exchange(true)) {
            crabe::shared::Logger::getInstance().info(
                "WorldRenderer3D: first HDR scene draw ({}x{}, segs={}, thickness={:.1f}px, reversedZ=1).",
                width, height, segCount, cb->thicknessPx);
        }

        ID3D11Buffer* vb = _vertexBuffer.Get();
        const UINT stride = sizeof(WorldVertex3D);
        const UINT offset = 0;
        context->IASetInputLayout(_inputLayout.Get());
        context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);

        ID3D11Buffer* cbRaw = _constantBuffer.Get();
        context->VSSetShader(_vertexShader.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, &cbRaw);
        context->GSSetShader(_geometryShader.Get(), nullptr, 0);
        context->GSSetConstantBuffers(0, 1, &cbRaw);
        context->PSSetShader(_pixelShader.Get(), nullptr, 0);

        context->Draw(static_cast<UINT>(segCount * 2), 0);
    }
    _inDraw = false;
    _lastSceneDrawFrame.store(_frameIndex.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

void WorldRenderer3D::handleOMSetRenderTargets(ID3D11DeviceContext* context,
                                               UINT numViews,
                                               ID3D11RenderTargetView* const* renderTargetViews,
                                               ID3D11DepthStencilView* depthStencilView)
{
    if (_traceFramesRemaining.load(std::memory_order_relaxed) > 0)
        traceTransition(context, numViews, renderTargetViews, depthStencilView);

    const UINT bbW = _backBufferWidth.load(std::memory_order_relaxed);
    const UINT bbH = _backBufferHeight.load(std::memory_order_relaxed);

    UINT rtvW = 0, rtvH = 0, rtvS = 0, rtvBind = 0;
    DXGI_FORMAT rtvTexFmt = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT rtvViewFmt = DXGI_FORMAT_UNKNOWN;
    ID3D11RenderTargetView* firstRtv = (numViews > 0 && renderTargetViews) ? renderTargetViews[0] : nullptr;
    if (firstRtv) {
        D3D11_RENDER_TARGET_VIEW_DESC rd{};
        firstRtv->GetDesc(&rd);
        rtvViewFmt = rd.Format;
        queryTextureDesc(firstRtv, rtvW, rtvH, rtvS, rtvTexFmt, rtvBind);
    }

    const bool isHdrSceneBind = firstRtv && depthStencilView != nullptr && numViews == 1
        && bbW > 0 && bbH > 0
        && rtvW == bbW && rtvH == bbH
        && isHdrSceneColorFormat(rtvViewFmt != DXGI_FORMAT_UNKNOWN ? rtvViewFmt : rtvTexFmt);

    if (isHdrSceneBind) {
        UINT dsvW = 0, dsvH = 0, dsvS = 0, dsvBind = 0;
        DXGI_FORMAT dsvTexFmt = DXGI_FORMAT_UNKNOWN;
        if (queryTextureDesc(depthStencilView, dsvW, dsvH, dsvS, dsvTexFmt, dsvBind)
            && dsvW == bbW && dsvH == bbH) {
            Microsoft::WRL::ComPtr<ID3D11DepthStencilState> ds;
            UINT ref = 0;
            context->OMGetDepthStencilState(&ds, &ref);
            if (ds) {
                D3D11_DEPTH_STENCIL_DESC dsd{};
                ds->GetDesc(&dsd);
                if (dsd.DepthEnable && (dsd.DepthFunc == D3D11_COMPARISON_LESS
                                        || dsd.DepthFunc == D3D11_COMPARISON_LESS_EQUAL
                                        || dsd.DepthFunc == D3D11_COMPARISON_GREATER
                                        || dsd.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL)) {
                    _lastSceneDepthFunc = dsd.DepthFunc;
                }
            }
            _inScenePass = true;
            _lastSceneRtv = firstRtv;
            _lastSceneDsv = depthStencilView;
            _lastSceneW = rtvW;
            _lastSceneH = rtvH;
            return;
        }
    }

    // Track scene depth polarity from full-res depth pre-pass / G-buffer binds as well.
    if (depthStencilView && bbW > 0 && bbH > 0) {
        UINT dsvW = 0, dsvH = 0, dsvS = 0, dsvBind = 0;
        DXGI_FORMAT dsvTexFmt = DXGI_FORMAT_UNKNOWN;
        if (queryTextureDesc(depthStencilView, dsvW, dsvH, dsvS, dsvTexFmt, dsvBind)
            && dsvW == bbW && dsvH == bbH) {
            Microsoft::WRL::ComPtr<ID3D11DepthStencilState> ds;
            UINT ref = 0;
            context->OMGetDepthStencilState(&ds, &ref);
            if (ds) {
                D3D11_DEPTH_STENCIL_DESC dsd{};
                ds->GetDesc(&dsd);
                if (dsd.DepthEnable && (dsd.DepthFunc == D3D11_COMPARISON_LESS
                                        || dsd.DepthFunc == D3D11_COMPARISON_LESS_EQUAL
                                        || dsd.DepthFunc == D3D11_COMPARISON_GREATER
                                        || dsd.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL)) {
                    _lastSceneDepthFunc = dsd.DepthFunc;
                }
            }
        }
    }

    // Leaving the main HDR color+depth scene pass -> draw depth-tested 3D lines once.
    // Specifically fires when transitioning away from R16G16B16A16_FLOAT + DSV (before bloom/FXAA/HUD).
    if (_inScenePass && !_drawnThisFrame && _lastSceneRtv && _lastSceneDsv) {
        const bool leavingToNoDepthOrDifferentRt = (depthStencilView == nullptr || firstRtv != _lastSceneRtv.Get());
        if (leavingToNoDepthOrDifferentRt) {
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv = _lastSceneRtv;
            Microsoft::WRL::ComPtr<ID3D11DepthStencilView> dsv = _lastSceneDsv;
            _inScenePass = false;
            _lastSceneRtv.Reset();
            _lastSceneDsv.Reset();
            _drawnThisFrame = true;
            drawPendingIntoCurrentPass(context, rtv.Get(), dsv.Get(),
                                       _lastSceneW, _lastSceneH, _lastSceneDepthFunc);
        }
    }
}

void STDMETHODCALLTYPE WorldRenderer3D::hkOMSetRenderTargets(
    ID3D11DeviceContext* context,
    UINT numViews,
    ID3D11RenderTargetView* const* renderTargetViews,
    ID3D11DepthStencilView* depthStencilView)
{
    WorldRenderer3D& self = WorldRenderer3D::get();
    const auto orig = reinterpret_cast<OMSetRenderTargetsFn>(self._hookOMSetRenderTargets.getOriginal());

    if (!self._inDraw && context == self._context && self._attached) {
        self.handleOMSetRenderTargets(context, numViews, renderTargetViews, depthStencilView);
    }

    if (orig)
        orig(context, numViews, renderTargetViews, depthStencilView);
}

} // namespace crabe::presentation
