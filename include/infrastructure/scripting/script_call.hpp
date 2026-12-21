/*
** CrabeLoader
** File description:
** Declares an internal Script VM call builder with typed arguments, returns, and frame checks.
** Keeps ScriptFrame private to the loader infrastructure and guards native calls with SEH.
** Not part of the public plugin C ABI and performs no native name resolution on its own.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_SCRIPT_CALL_HPP_
#define CRABELOADER_INFRASTRUCTURE_SCRIPT_CALL_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace crabe::infrastructure {

enum class ScriptValueType : std::uint32_t {
    Int = 0,
    Float = 1,
    String = 2,
    Handle = 3,
};

struct ScriptSlot {
    std::uint32_t type{0};
    std::uint32_t bits{0};
};
static_assert(std::is_standard_layout_v<ScriptSlot>);
static_assert(sizeof(ScriptSlot) == 8);
static_assert(offsetof(ScriptSlot, type) == 0x00);
static_assert(offsetof(ScriptSlot, bits) == 0x04);

struct ScriptFrame {
    std::array<std::uint8_t, 0x0C> unused0{};
    ScriptSlot*** values{nullptr};
    std::array<std::uint8_t, 0x20 - 0x10> unused1{};
    std::int32_t* top{nullptr};
};
static_assert(std::is_standard_layout_v<ScriptFrame>);
static_assert(offsetof(ScriptFrame, values) == 0x0C);
static_assert(offsetof(ScriptFrame, top) == 0x20);

using ScriptNativeFn = void(__cdecl*)(ScriptFrame* frame);

enum class ScriptCallError : std::uint8_t {
    NullHandler,
    StackFull,
    StackBoundsExceeded,
    StackImbalance,
    Faulted,
};

/// Returns a short human-readable description of a ScriptCallError.
[[nodiscard]] std::string_view describe(ScriptCallError error) noexcept;

/// Builds a private ScriptFrame, invokes a native handler under SEH, and checks stack balance.
class ScriptCall final {
public:
    static constexpr std::size_t kMaxSlots = 64;

    ScriptCall() = default;

    /// Clears arguments, results, and owned string storage so the frame can be reused.
    void reset() noexcept;

    /// Pushes a 32-bit signed integer argument onto the frame.
    [[nodiscard]] bool pushInt(std::int32_t value) noexcept;

    /// Pushes a 32-bit unsigned integer argument onto the frame.
    [[nodiscard]] bool pushUInt(std::uint32_t value) noexcept;

    /// Pushes a 32-bit IEEE float argument onto the frame.
    [[nodiscard]] bool pushFloat(float value) noexcept;

    /// Pushes a boolean argument encoded as a script integer (0 or 1).
    [[nodiscard]] bool pushBool(bool value) noexcept;

    /// Pushes an opaque script handle value onto the frame.
    [[nodiscard]] bool pushHandle(std::uint32_t handle) noexcept;

    /// Copies text into stable storage and pushes a null-terminated string argument.
    [[nodiscard]] bool pushString(std::string_view text);

    /// Copies text into stable storage and pushes it; returns false when text is null.
    [[nodiscard]] bool pushString(const char* text);

    /// Calls handler under CrashHandler::runGuarded and verifies the resulting stack top.
    /// Restores the stack top and returns an error on fault, bounds failure, or count mismatch.
    [[nodiscard]] std::expected<std::int32_t, ScriptCallError> invoke(
        ScriptNativeFn handler,
        const char* contextLabel = nullptr,
        std::optional<std::int32_t> expectedReturns = std::nullopt);

    /// Current stack top (argument count before invoke, result count after successful invoke).
    [[nodiscard]] std::int32_t stackTop() const noexcept;

    /// Number of arguments queued by push* calls prior to the last invoke/reset.
    [[nodiscard]] std::size_t argumentCount() const noexcept;

    /// Returns the value type tag at slot index when within [0, stackTop()).
    [[nodiscard]] std::optional<ScriptValueType> valueType(std::size_t index) const noexcept;

    /// Extracts a signed integer from slot index if in bounds and tagged Int.
    [[nodiscard]] std::optional<std::int32_t> getInt(std::size_t index) const noexcept;

    /// Extracts an unsigned integer from slot index if in bounds and tagged Int or Handle.
    [[nodiscard]] std::optional<std::uint32_t> getUInt(std::size_t index) const noexcept;

    /// Extracts a float from slot index if in bounds and tagged Float.
    [[nodiscard]] std::optional<float> getFloat(std::size_t index) const noexcept;

    /// Extracts a boolean from slot index if in bounds and tagged Int (non-zero is true).
    [[nodiscard]] std::optional<bool> getBool(std::size_t index) const noexcept;

    /// Extracts a handle from slot index if in bounds and tagged Handle.
    [[nodiscard]] std::optional<std::uint32_t> getHandle(std::size_t index) const noexcept;

    /// Extracts a string view from slot index if in bounds, tagged String, and non-null.
    [[nodiscard]] std::optional<std::string_view> getString(std::size_t index) const noexcept;

private:
    [[nodiscard]] bool pushRaw(ScriptValueType type, std::uint32_t bits) noexcept;
    [[nodiscard]] const ScriptSlot* slotAt(std::size_t index) const noexcept;

    std::array<ScriptSlot, kMaxSlots> _slots{};
    std::deque<std::string> _ownedStrings;
    std::int32_t _top{0};
    std::size_t _argumentCount{0};
};

} // namespace crabe::infrastructure

#endif /* !CRABELOADER_INFRASTRUCTURE_SCRIPT_CALL_HPP_ */
