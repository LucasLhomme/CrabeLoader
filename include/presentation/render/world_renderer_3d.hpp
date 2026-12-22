/*
** CrabeLoader
** File description:
** Renders 3D debug geometry directly into the game's D3D11 scene render pass with hardware
** depth testing against walls, terrain, props and actors. Hooks ID3D11DeviceContext::
** OMSetRenderTargets to detect the end of the main 3D scene pass before post-processing/HUD.
**
** Authors: @LucasLhomme
*/

#ifndef WORLD_RENDERER_3D_HPP_
#define WORLD_RENDERER_3D_HPP_

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "infrastructure/hooking/hook.hpp"

namespace crabe::presentation {

    struct WorldVertex3D final {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float r = 1.0f;
        float g = 1.0f;
        float b = 1.0f;
        float a = 1.0f;
    };

    struct WorldLineSegment3D final {
        WorldVertex3D a;
        WorldVertex3D b;
        int playerId = 0;
    };

    using WorldViewProjMatrix = std::array<float, 16>;
    using WorldViewProjResolver = bool (*)(int playerId, WorldViewProjMatrix& outMatrix);

    class WorldRenderer3D final {
    public:
        // Returns the singleton instance of WorldRenderer3D.
        static WorldRenderer3D& get();

        // Attaches to the game's D3D11 device/context, creates GPU resources and hooks
        // OMSetRenderTargets on the immediate context. Render thread only.
        bool attach(ID3D11Device* device, ID3D11DeviceContext* context,
                    UINT backBufferWidth, UINT backBufferHeight);

        // Updates expected back-buffer dimensions after ResizeBuffers.
        void onResize(UINT backBufferWidth, UINT backBufferHeight) noexcept;

        // Removes the OMSetRenderTargets hook and releases all GPU objects. Render thread only.
        void detach();

        // Sets the callback used to read the active camera ViewProjection matrix on the render thread.
        static void setViewProjResolver(WorldViewProjResolver resolver);

        // Replaces the pending 3D line batch published from DrawBuffer (thread-safe).
        void submitLines(std::vector<WorldLineSegment3D> lines);

        // Returns true if the renderer successfully intercepted and drew into the scene pass recently.
        bool isScenePassActive() const noexcept;

        // Marks the start of a new frame from hkPresent (advances frame counters and diagnostic trace).
        void onPresent();

        // Triggers a one-shot diagnostic trace of OMSetRenderTargets transitions on the next frame(s).
        void requestPassTrace(std::uint32_t frameCount = 1) noexcept;

    private:
        WorldRenderer3D() = default;
        ~WorldRenderer3D() = default;
        WorldRenderer3D(const WorldRenderer3D&) = delete;
        WorldRenderer3D& operator=(const WorldRenderer3D&) = delete;

        bool createPipeline(ID3D11Device* device);
        bool ensureVertexBuffer(ID3D11Device* device, std::size_t vertexCount);
        void handleOMSetRenderTargets(ID3D11DeviceContext* context,
                                      UINT numViews,
                                      ID3D11RenderTargetView* const* renderTargetViews,
                                      ID3D11DepthStencilView* depthStencilView);
        void drawPendingIntoCurrentPass(ID3D11DeviceContext* context,
                                        ID3D11RenderTargetView* targetRtv,
                                        ID3D11DepthStencilView* targetDsv,
                                        UINT width,
                                        UINT height,
                                        D3D11_COMPARISON_FUNC sceneDepthFunc);
        void traceTransition(ID3D11DeviceContext* context,
                             UINT numViews,
                             ID3D11RenderTargetView* const* renderTargetViews,
                             ID3D11DepthStencilView* depthStencilView);

        static void STDMETHODCALLTYPE hkOMSetRenderTargets(ID3D11DeviceContext* context,
                                                           UINT numViews,
                                                           ID3D11RenderTargetView* const* renderTargetViews,
                                                           ID3D11DepthStencilView* depthStencilView);

        using OMSetRenderTargetsFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,
                                                              UINT,
                                                              ID3D11RenderTargetView* const*,
                                                              ID3D11DepthStencilView*);

        crabe::infrastructure::Hook _hookOMSetRenderTargets;

        ID3D11Device* _device = nullptr;
        ID3D11DeviceContext* _context = nullptr;

        Microsoft::WRL::ComPtr<ID3D11VertexShader> _vertexShader;
        Microsoft::WRL::ComPtr<ID3D11GeometryShader> _geometryShader;
        Microsoft::WRL::ComPtr<ID3D11PixelShader> _pixelShader;
        Microsoft::WRL::ComPtr<ID3D11InputLayout> _inputLayout;
        Microsoft::WRL::ComPtr<ID3D11Buffer> _constantBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> _vertexBuffer;
        std::size_t _vertexCapacity = 0;

        Microsoft::WRL::ComPtr<ID3D11BlendState> _blendState;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> _rasterState;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> _depthStateLessEq;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> _depthStateGreaterEq;

        // Pending lines published by DrawBuffer and consumed inside the game's scene pass.
        mutable std::mutex _batchMutex;
        std::vector<WorldLineSegment3D> _pendingLines;
        std::vector<WorldLineSegment3D> _renderLines;

        // Active scene pass state tracked on the render thread.
        std::atomic<UINT> _backBufferWidth{0};
        std::atomic<UINT> _backBufferHeight{0};
        std::atomic<std::uint64_t> _frameIndex{0};
        std::atomic<std::uint64_t> _lastSceneDrawFrame{0};
        std::atomic<std::uint32_t> _traceFramesRemaining{0};
        std::uint32_t _traceCallIndex = 0;

        bool _attached = false;
        bool _inDraw = false;
        bool _inScenePass = false;
        bool _drawnThisFrame = false;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> _lastSceneRtv;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> _lastSceneDsv;
        UINT _lastSceneW = 0;
        UINT _lastSceneH = 0;
        D3D11_COMPARISON_FUNC _lastSceneDepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    };

} // namespace crabe::presentation

#endif /* !WORLD_RENDERER_3D_HPP_ */
