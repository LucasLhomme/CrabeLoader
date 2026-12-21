/*
** CrabeLoader
** File description:
** Offline unit tests for constexpr Jenkins lookup2 hashing and ScriptCall frame handling.
** Verifies lookup2 vectors, ASCII case folding, ScriptFrame layout, and typed marshaling.
** Exercises SEH fault recovery and stack top restoration without launching the game process.
**
** Authors: @LucasLhomme
*/

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>

#include "infrastructure/scripting/script_call.hpp"
#include "shared/hash_key.hpp"

namespace {

int g_checks = 0;

void require(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

using crabe::infrastructure::ScriptCall;
using crabe::infrastructure::ScriptCallError;
using crabe::infrastructure::ScriptFrame;
using crabe::infrastructure::ScriptSlot;
using crabe::infrastructure::ScriptValueType;
using crabe::shared::hashKey;
using crabe::shared::hashKeyExact;

// Compile-time checks proving constexpr evaluation and frame ABI invariants.
static_assert(hashKey("") == 0xBD49D10Du);
static_assert(hashKey("", 1u) == 0x6DDFB8C9u);
static_assert(hashKey("0123456789ab") == 0x92F31AD0u);
static_assert(hashKey("0123456789abc") == 0x88C1BD29u);
static_assert(hashKey("Four score and seven years ago") == 0x99D8D0B5u);
static_assert(hashKey("four score and seven years ago") == 0x99D8D0B5u);
static_assert(hashKeyExact("Four score and seven years ago") == 0x50F2424Bu);
static_assert(hashKeyExact("Four score and seven years ago", 1u) == 0x89DEAE7Eu);
static_assert(hashKeyExact("four score and seven years ago") == 0x99D8D0B5u);

static_assert(std::is_standard_layout_v<ScriptSlot>);
static_assert(sizeof(ScriptSlot) == 8);
static_assert(offsetof(ScriptSlot, type) == 0x00);
static_assert(offsetof(ScriptSlot, bits) == 0x04);
static_assert(std::is_standard_layout_v<ScriptFrame>);
static_assert(offsetof(ScriptFrame, values) == 0x0C);
static_assert(offsetof(ScriptFrame, top) == 0x20);

void testHashKeyVectors()
{
    struct Vector {
        std::string_view input;
        std::uint32_t seed;
        std::uint32_t expectedExact;
    };

    constexpr Vector kVectors[] = {
        { "",                           0u,          0xBD49D10Du },
        { "0",                          0u,          0xF18A3536u },
        { "01",                         0u,          0x30E31EC8u },
        { "012",                        0u,          0x0E0BF77Fu },
        { "0123",                       0u,          0x8EE6C7CAu },
        { "01234",                      0u,          0x1146D1D3u },
        { "012345",                     0u,          0xCBF52C50u },
        { "0123456",                    0u,          0xEC12D976u },
        { "01234567",                   0u,          0xF7099881u },
        { "012345678",                  0u,          0xE5FE2231u },
        { "0123456789",                 0u,          0x4F30A7EBu },
        { "0123456789a",                0u,          0x90D7829Eu },
        { "0123456789ab",               0u,          0x92F31AD0u },
        { "0123456789abc",              0u,          0x88C1BD29u },
        { "0123456789abcdefghijklmn",   0u,          0x1F147AC1u },
        { "0123456789abcdefghijklmnop", 0u,          0xD0414C57u },
        { "Four score and seven years ago", 0u,      0x50F2424Bu },
        { "Four score and seven years ago", 1u,      0x89DEAE7Eu },
        { "Four score and seven years ago", 0x12345678u, 0x6747FD70u },
        { "four score and seven years ago", 0u,      0x99D8D0B5u },
    };

    for (const Vector& vec : kVectors) {
        require(hashKeyExact(vec.input, vec.seed) == vec.expectedExact,
                "lookup2 exact vector matches for '" + std::string(vec.input) + "'");
    }

    // Determinism and case-folding checks (ASCII A-Z only).
    require(hashKey("HelloWorld") == hashKey("helloworld"), "hashKey folds uppercase to lowercase");
    require(hashKey("REALM_DORY_01") == hashKey("realm_dory_01"), "hashKey handles mixed tokens");
    require(hashKey("@[AZaz]") == 0x28CEAA61u, "hashKey folds only A-Z, leaving @ and [ unchanged");
    require(hashKeyExact("@[AZaz]") == 0x813E9BFAu, "hashKeyExact preserves case");

    // Non-ASCII high bytes must not sign-extend or be folded.
    constexpr char kHighUpper[] = { '\x80', '\xC3', '\xFF', 'A' };
    constexpr char kHighLower[] = { '\x80', '\xC3', '\xFF', 'a' };
    const std::string_view highUpper(kHighUpper, sizeof(kHighUpper));
    const std::string_view highLower(kHighLower, sizeof(kHighLower));
    require(hashKeyExact(highUpper) == 0x9CF9900Du, "high bytes do not sign-extend (upper)");
    require(hashKeyExact(highLower) == 0x1CF9BD87u, "high bytes do not sign-extend (lower)");
    require(hashKey(highUpper) == hashKey(highLower), "high bytes preserved while ASCII folds");

    // Distinct keys should produce distinct hashes.
    require(hashKey("a") != hashKey("b"), "adjacent single-char keys differ");
    require(hashKey("foo") != hashKey("foo", 1u), "seed alters hash output");
}

struct CapturedArgs {
    std::int32_t initialTop{0};
    std::int32_t intVal{0};
    std::uint32_t uintVal{0};
    float floatVal{0.0f};
    bool boolVal{false};
    std::uint32_t handleVal{0};
    std::string stringVal;
    bool typesOk{false};
};

CapturedArgs g_captured{};
constexpr const char* kReturnedText = "sky_loaded_ok";

void __cdecl fakeTypedNative(ScriptFrame* frame)
{
    g_captured = {};
    g_captured.initialTop = *frame->top;
    ScriptSlot* slots = **frame->values;

    auto pop = [&]() -> ScriptSlot {
        --(*frame->top);
        return slots[*frame->top];
    };

    const ScriptSlot sStr = pop();
    const ScriptSlot sHandle = pop();
    const ScriptSlot sBool = pop();
    const ScriptSlot sFloat = pop();
    const ScriptSlot sUInt = pop();
    const ScriptSlot sInt = pop();

    g_captured.typesOk =
        sInt.type == static_cast<std::uint32_t>(ScriptValueType::Int)
        && sUInt.type == static_cast<std::uint32_t>(ScriptValueType::Int)
        && sFloat.type == static_cast<std::uint32_t>(ScriptValueType::Float)
        && sBool.type == static_cast<std::uint32_t>(ScriptValueType::Int)
        && sHandle.type == static_cast<std::uint32_t>(ScriptValueType::Handle)
        && sStr.type == static_cast<std::uint32_t>(ScriptValueType::String);

    g_captured.intVal = std::bit_cast<std::int32_t>(sInt.bits);
    g_captured.uintVal = sUInt.bits;
    g_captured.floatVal = std::bit_cast<float>(sFloat.bits);
    g_captured.boolVal = sBool.bits != 0u;
    g_captured.handleVal = sHandle.bits;
    const auto* str = reinterpret_cast<const char*>(static_cast<std::uintptr_t>(sStr.bits));
    if (str) {
        g_captured.stringVal = str;
    }

    auto push = [&](ScriptValueType type, std::uint32_t bits) {
        slots[*frame->top] = ScriptSlot{ static_cast<std::uint32_t>(type), bits };
        ++(*frame->top);
    };

    push(ScriptValueType::Int, std::bit_cast<std::uint32_t>(std::int32_t{-99}));
    push(ScriptValueType::Float, std::bit_cast<std::uint32_t>(3.5f));
    push(ScriptValueType::Int, 1u);
    push(ScriptValueType::Handle, 0xCAFEBABEu);
    push(ScriptValueType::String,
         static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(kReturnedText)));
}

void __cdecl fakeVoidStringNative(ScriptFrame* frame)
{
    ScriptSlot* slots = **frame->values;
    --(*frame->top);
    const ScriptSlot sStr = slots[*frame->top];
    const auto* str = reinterpret_cast<const char*>(static_cast<std::uintptr_t>(sStr.bits));
    g_captured.stringVal = str ? str : "";
}

void __cdecl fakeImbalancedNative(ScriptFrame* frame)
{
    // Leaves two slots on the stack regardless of what caller expected.
    *frame->top = 2;
}

void __cdecl fakeUnderflowNative(ScriptFrame* frame)
{
    *frame->top = -1;
}

void __cdecl fakeOverflowNative(ScriptFrame* frame)
{
    *frame->top = static_cast<std::int32_t>(ScriptCall::kMaxSlots) + 1;
}

void __cdecl fakeFaultingNative(ScriptFrame* frame)
{
    *frame->top = 0;
    volatile int* bad = nullptr;
    *bad = 42;
}

void testScriptCallTypedRoundTrip()
{
    ScriptCall call;
    const std::string backing = "prefix_dory_slice_suffix";
    const std::string_view nonNullTerminated(backing.data() + 7, 10); // "dory_slice"

    require(call.pushInt(-42), "pushInt succeeds");
    require(call.pushUInt(0x80000005u), "pushUInt succeeds");
    require(call.pushFloat(1.25f), "pushFloat succeeds");
    require(call.pushBool(true), "pushBool succeeds");
    require(call.pushHandle(0x12345678u), "pushHandle succeeds");
    require(call.pushString(nonNullTerminated), "pushString(string_view) succeeds");
    require(!call.pushString(static_cast<const char*>(nullptr)), "pushString(nullptr) rejected");
    require(call.stackTop() == 6, "stackTop reflects six pushed args");
    require(call.argumentCount() == 6, "argumentCount reflects six pushed args");

    const auto result = call.invoke(&fakeTypedNative, "test::fakeTypedNative", 5);
    require(result.has_value() && *result == 5, "invoke returns expected count 5");
    require(call.stackTop() == 5, "stackTop is 5 after invoke");

    require(g_captured.initialTop == 6, "native saw initial top 6");
    require(g_captured.typesOk, "native saw matching ScriptValueType tags");
    require(g_captured.intVal == -42, "native read signed int");
    require(g_captured.uintVal == 0x80000005u, "native read unsigned int");
    require(std::fabs(g_captured.floatVal - 1.25f) < 1e-6f, "native read float");
    require(g_captured.boolVal, "native read bool");
    require(g_captured.handleVal == 0x12345678u, "native read handle");
    require(g_captured.stringVal == "dory_slice", "non-null-terminated string_view was copied cleanly");

    require(call.getInt(0) == -99, "getInt extracts result 0");
    require(call.getUInt(0).has_value(), "getUInt accepts Int slot");
    require(!call.getFloat(0).has_value(), "getFloat rejects Int slot");
    require(call.getFloat(1).has_value() && std::fabs(*call.getFloat(1) - 3.5f) < 1e-6f,
            "getFloat extracts result 1");
    require(call.getBool(2) == true, "getBool extracts result 2");
    require(call.getHandle(3) == 0xCAFEBABEu, "getHandle extracts result 3");
    require(call.getUInt(3) == 0xCAFEBABEu, "getUInt accepts Handle slot");
    require(call.getString(4) == kReturnedText, "getString extracts result 4");
    require(!call.getString(5).has_value(), "out-of-bounds getString returns nullopt");
    require(!call.valueType(5).has_value(), "out-of-bounds valueType returns nullopt");

    call.reset();
    require(call.stackTop() == 0, "reset clears stackTop");
    require(call.argumentCount() == 0, "reset clears argumentCount");
    require(!call.valueType(0).has_value(), "reset clears visible slots");
}

void testScriptCallVoidAndBalanceRecovery()
{
    ScriptCall call;
    require(call.pushString("DORY_REALM"), "pushString succeeds for void native");
    const auto voidRes = call.invoke(&fakeVoidStringNative, "test::void", 0);
    require(voidRes.has_value() && *voidRes == 0, "void native balanced at 0 succeeds");
    require(g_captured.stringVal == "DORY_REALM", "void native received pushed string");

    call.reset();
    require(call.pushInt(1) && call.pushInt(2) && call.pushInt(3), "pushed 3 args");
    require(call.stackTop() == 3, "stackTop is 3 before error calls");

    const auto nullRes = call.invoke(nullptr, "test::null", 0);
    require(!nullRes.has_value() && nullRes.error() == ScriptCallError::NullHandler,
            "null handler rejected");
    require(call.stackTop() == 3, "stackTop unchanged after null handler");

    const auto imbalanceRes = call.invoke(&fakeImbalancedNative, "test::imbalance", 0);
    require(!imbalanceRes.has_value() && imbalanceRes.error() == ScriptCallError::StackImbalance,
            "stack imbalance detected when expected != actual");
    require(call.stackTop() == 3, "stackTop restored to 3 after imbalance");

    const auto underflowRes = call.invoke(&fakeUnderflowNative, "test::underflow");
    require(!underflowRes.has_value() && underflowRes.error() == ScriptCallError::StackBoundsExceeded,
            "stack underflow detected");
    require(call.stackTop() == 3, "stackTop restored to 3 after underflow");

    const auto overflowRes = call.invoke(&fakeOverflowNative, "test::overflow");
    require(!overflowRes.has_value() && overflowRes.error() == ScriptCallError::StackBoundsExceeded,
            "stack overflow detected");
    require(call.stackTop() == 3, "stackTop restored to 3 after overflow");

    const auto faultRes = call.invoke(&fakeFaultingNative, "test::fault", 0);
    require(!faultRes.has_value() && faultRes.error() == ScriptCallError::Faulted,
            "SEH fault trapped cleanly");
    require(call.stackTop() == 3, "stackTop restored to 3 after SEH fault");

    // Capacity boundary check.
    call.reset();
    for (std::size_t i = 0; i < ScriptCall::kMaxSlots; ++i) {
        require(call.pushInt(static_cast<std::int32_t>(i)), "push within capacity succeeds");
    }
    require(!call.pushInt(999), "push past kMaxSlots rejected");
    require(!call.pushString("overflow"), "pushString past kMaxSlots rejected");

    require(!crabe::infrastructure::describe(ScriptCallError::NullHandler).empty(), "describe NullHandler");
    require(!crabe::infrastructure::describe(ScriptCallError::StackFull).empty(), "describe StackFull");
    require(!crabe::infrastructure::describe(ScriptCallError::StackBoundsExceeded).empty(),
            "describe StackBoundsExceeded");
    require(!crabe::infrastructure::describe(ScriptCallError::StackImbalance).empty(),
            "describe StackImbalance");
    require(!crabe::infrastructure::describe(ScriptCallError::Faulted).empty(), "describe Faulted");
}

} // namespace

int main()
{
    testHashKeyVectors();
    testScriptCallTypedRoundTrip();
    testScriptCallVoidAndBalanceRecovery();
    std::cout << "[OK] test_hash_key_and_script_call: " << g_checks << " checks passed." << std::endl;
    return 0;
}
