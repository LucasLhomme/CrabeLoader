/*
** CrabeLoader
** File description:
** Implements typed argument marshaling, SEH-guarded dispatch, and stack balance checks.
** Restores the previous stack top whenever a native faults or leaves an unexpected slot count.
** Assumes 32-bit pointers matching the Win32 game process and owns pushed strings via deque.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/scripting/script_call.hpp"

#include <bit>

#include "infrastructure/diagnostics/crash_handler.hpp"
#include "shared/logger.hpp"

namespace crabe::infrastructure {

static_assert(sizeof(const char*) == sizeof(std::uint32_t),
              "ScriptSlot payload requires 32-bit pointers");

std::string_view describe(ScriptCallError error) noexcept
{
    switch (error) {
        case ScriptCallError::NullHandler:         return "null native handler";
        case ScriptCallError::StackFull:           return "script frame capacity reached";
        case ScriptCallError::StackBoundsExceeded: return "script frame stack top out of bounds";
        case ScriptCallError::StackImbalance:      return "script frame stack imbalance";
        case ScriptCallError::Faulted:             return "script native faulted";
    }
    return "unknown script call error";
}

void ScriptCall::reset() noexcept
{
    _slots.fill(ScriptSlot{});
    _ownedStrings.clear();
    _top = 0;
    _argumentCount = 0;
}

bool ScriptCall::pushRaw(ScriptValueType type, std::uint32_t bits) noexcept
{
    if (_top < 0 || static_cast<std::size_t>(_top) >= kMaxSlots) {
        return false;
    }
    _slots[static_cast<std::size_t>(_top)] = ScriptSlot{
        static_cast<std::uint32_t>(type),
        bits,
    };
    ++_top;
    _argumentCount = static_cast<std::size_t>(_top);
    return true;
}

bool ScriptCall::pushInt(std::int32_t value) noexcept
{
    return pushRaw(ScriptValueType::Int, std::bit_cast<std::uint32_t>(value));
}

bool ScriptCall::pushUInt(std::uint32_t value) noexcept
{
    return pushRaw(ScriptValueType::Int, value);
}

bool ScriptCall::pushFloat(float value) noexcept
{
    return pushRaw(ScriptValueType::Float, std::bit_cast<std::uint32_t>(value));
}

bool ScriptCall::pushBool(bool value) noexcept
{
    return pushRaw(ScriptValueType::Int, value ? 1u : 0u);
}

bool ScriptCall::pushHandle(std::uint32_t handle) noexcept
{
    return pushRaw(ScriptValueType::Handle, handle);
}

bool ScriptCall::pushString(std::string_view text)
{
    if (_top < 0 || static_cast<std::size_t>(_top) >= kMaxSlots) {
        return false;
    }
    std::string& stored = _ownedStrings.emplace_back(text);
    const auto address = reinterpret_cast<std::uintptr_t>(stored.c_str());
    return pushRaw(ScriptValueType::String, static_cast<std::uint32_t>(address));
}

bool ScriptCall::pushString(const char* text)
{
    if (!text) {
        return false;
    }
    return pushString(std::string_view{text});
}

std::expected<std::int32_t, ScriptCallError> ScriptCall::invoke(
    ScriptNativeFn handler,
    const char* contextLabel,
    std::optional<std::int32_t> expectedReturns)
{
    if (!handler) {
        return std::unexpected(ScriptCallError::NullHandler);
    }
    if (_top < 0 || static_cast<std::size_t>(_top) > kMaxSlots) {
        return std::unexpected(ScriptCallError::StackBoundsExceeded);
    }

    const char* label = contextLabel ? contextLabel : "ScriptCall::invoke";
    const std::int32_t topBefore = _top;
    _argumentCount = static_cast<std::size_t>(topBefore);

    ScriptSlot* slotsPtr = _slots.data();
    ScriptSlot** slotsRef = &slotsPtr;
    ScriptFrame frame{};
    frame.values = &slotsRef;
    frame.top = &_top;

    const bool completed = CrashHandler::runGuarded([&] { handler(&frame); }, label);
    auto& logger = crabe::shared::Logger::getInstance();

    if (!completed) {
        _top = topBefore;
        logger.warning("ScriptCall: [{}] faulted; restored stack top to {}.", label, topBefore);
        return std::unexpected(ScriptCallError::Faulted);
    }

    if (_top < 0 || static_cast<std::size_t>(_top) > kMaxSlots) {
        const std::int32_t corruptedTop = _top;
        _top = topBefore;
        logger.warning("ScriptCall: [{}] left stack top out of bounds ({}, before={}); restored stack top.",
                       label, corruptedTop, topBefore);
        return std::unexpected(ScriptCallError::StackBoundsExceeded);
    }

    if (expectedReturns.has_value() && _top != *expectedReturns) {
        const std::int32_t actualTop = _top;
        _top = topBefore;
        logger.warning("ScriptCall: [{}] stack imbalance (expected={}, actual={}, before={}); restored stack top.",
                       label, *expectedReturns, actualTop, topBefore);
        return std::unexpected(ScriptCallError::StackImbalance);
    }

    return _top;
}

std::int32_t ScriptCall::stackTop() const noexcept
{
    return _top;
}

std::size_t ScriptCall::argumentCount() const noexcept
{
    return _argumentCount;
}

const ScriptSlot* ScriptCall::slotAt(std::size_t index) const noexcept
{
    if (_top < 0 || index >= static_cast<std::size_t>(_top) || index >= kMaxSlots) {
        return nullptr;
    }
    return &_slots[index];
}

std::optional<ScriptValueType> ScriptCall::valueType(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot) {
        return std::nullopt;
    }
    return static_cast<ScriptValueType>(slot->type);
}

std::optional<std::int32_t> ScriptCall::getInt(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot || slot->type != static_cast<std::uint32_t>(ScriptValueType::Int)) {
        return std::nullopt;
    }
    return std::bit_cast<std::int32_t>(slot->bits);
}

std::optional<std::uint32_t> ScriptCall::getUInt(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot) {
        return std::nullopt;
    }
    if (slot->type != static_cast<std::uint32_t>(ScriptValueType::Int)
        && slot->type != static_cast<std::uint32_t>(ScriptValueType::Handle)) {
        return std::nullopt;
    }
    return slot->bits;
}

std::optional<float> ScriptCall::getFloat(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot || slot->type != static_cast<std::uint32_t>(ScriptValueType::Float)) {
        return std::nullopt;
    }
    return std::bit_cast<float>(slot->bits);
}

std::optional<bool> ScriptCall::getBool(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot || slot->type != static_cast<std::uint32_t>(ScriptValueType::Int)) {
        return std::nullopt;
    }
    return slot->bits != 0u;
}

std::optional<std::uint32_t> ScriptCall::getHandle(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot || slot->type != static_cast<std::uint32_t>(ScriptValueType::Handle)) {
        return std::nullopt;
    }
    return slot->bits;
}

std::optional<std::string_view> ScriptCall::getString(std::size_t index) const noexcept
{
    const ScriptSlot* slot = slotAt(index);
    if (!slot || slot->type != static_cast<std::uint32_t>(ScriptValueType::String)) {
        return std::nullopt;
    }
    const auto* text = reinterpret_cast<const char*>(static_cast<std::uintptr_t>(slot->bits));
    if (!text) {
        return std::nullopt;
    }
    return std::string_view{text};
}

} // namespace crabe::infrastructure
