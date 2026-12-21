/*
** CrabeLoader
** File description:
** Unit tests for ChunkPatchStore: case-insensitive named matching, rule chaining and depth isolation.
** Runs offline against src/application/loader/loader_content.cpp with no game process or Lua VM hooks.
**
** Authors: @LucasLhomme
*/

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "application/loader/loader.hpp"

namespace {

using crabe::application::ChunkPatchStore;
using crabe::application::ChunkRule;

int g_checks = 0;

void require(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

void testNormalizeChunkName()
{
    require(ChunkPatchStore::normalizeChunkName("Presentation/SettingsMenu.lua") ==
                "presentation/settingsmenu.lua",
            "mixed-case path normalizes to lowercase");
    require(ChunkPatchStore::normalizeChunkName("@Presentation\\SettingsMenu.lua") ==
                "presentation/settingsmenu.lua",
            "leading @ and backslashes are normalized");
    require(ChunkPatchStore::normalizeChunkName("./Presentation/SettingsMenu.lua") ==
                "presentation/settingsmenu.lua",
            "leading ./ is stripped");
    require(ChunkPatchStore::normalizeChunkName("@././Presentation\\SettingsMenu.lua") ==
                "presentation/settingsmenu.lua",
            "combined @, repeated ./ and backslashes normalize cleanly");
    require(ChunkPatchStore::normalizeChunkName("@") == "",
            "lone @ normalizes to empty string");
}

void testCaseInsensitiveNamedMatching()
{
    ChunkPatchStore store;
    store.registerNamedPatch("presentation/settingsmenu.lua", "patchA()", "modA");
    store.armPatchIfNameMatched("@Presentation\\SettingsMenu.lua", 0);

    auto patches = store.takePatchesForDepth(0);
    require(patches.size() == 1, "mixed-case chunk matches lowercase rule key");
    require(patches[0].source == "patchA()", "single matched rule preserves exact source");
    require(patches[0].label == "modA", "single matched rule preserves exact label");

    store.clear();
    store.registerNamedPatch("PRESENTATION\\HUD.LUA", "patchB()", "modB");
    store.armPatchIfNameMatched("./presentation/hud.lua", 0);

    auto upperRule = store.takePatchForDepth(0);
    require(upperRule.has_value(), "lowercase chunk matches uppercase rule key");
    require(upperRule->source == "patchB()", "single rule via takePatchForDepth matches source");
    require(upperRule->label == "modB", "single rule via takePatchForDepth matches label");

    store.registerNamedPatch("@", "ignored()", "empty");
    store.armPatchIfNameMatched("@./", 0);
    require(store.takePatchesForDepth(0).empty(), "empty normalized names neither register nor match");
}

void testContentAndNamedRulesChainWithoutOverwrite()
{
    ChunkPatchStore store;
    const char* chunk = "local ActorList = {}\nlocal DataMap = {}";
    const size_t chunkSize = std::strlen(chunk);

    store.registerChunkPatch("ActorList", "content1()", "actor-patch");
    store.registerChunkPatch("DataMap", "content2()", "data-patch");
    store.registerNamedPatch("Presentation/Menu.lua", "named1()", "mod1");
    store.registerNamedPatch("presentation/MENU.LUA", "named2()", "mod2");

    store.armPatchIfMatched(chunk, chunkSize, 0);
    store.armPatchIfNameMatched("@./Presentation\\menu.lua", 0);

    auto patches = store.takePatchesForDepth(0);
    require(patches.size() == 4, "all content and named rules matching at depth 0 are retained");
    require(patches[0].source == "content1()" && patches[0].label == "actor-patch",
            "first content rule stays first");
    require(patches[1].source == "content2()" && patches[1].label == "data-patch",
            "second content rule is not skipped");
    require(patches[2].source == "named1()" && patches[2].label == "mod1",
            "first named rule does not overwrite content rules");
    require(patches[3].source == "named2()" && patches[3].label == "mod2",
            "second named rule chains in registration order");

    require(store.takePatchesForDepth(0).empty(), "depth 0 queue is empty after taking");
}

void testMergedTakePatchForDepthPreservesOrder()
{
    ChunkPatchStore store;
    store.registerNamedPatch("scripts/init.lua", "step1()", "one");
    store.registerNamedPatch("SCRIPTS/INIT.LUA", "step2()", "");
    store.registerNamedPatch("./Scripts\\Init.lua", "step3()", "three");

    store.armPatchIfNameMatched("scripts/init.lua", 0);

    auto merged = store.takePatchForDepth(0);
    require(merged.has_value(), "merged takePatchForDepth returns a rule");
    require(merged->source == "step1()\nstep2()\nstep3()", "merged sources preserve registration order");
    require(merged->label == "one + three", "merged labels skip empty labels cleanly");
}

void testNestedDepthIsolationAndUnwinding()
{
    ChunkPatchStore store;
    store.registerNamedPatch("outer.lua", "outer1()", "o1");
    store.registerNamedPatch("OUTER.LUA", "outer2()", "o2");
    store.registerNamedPatch("inner.lua", "inner1()", "i1");
    store.registerNamedPatch("orphan.lua", "orphan()", "stale");

    // Outer chunk arms two rules at depth 0, then enters pcall (depth becomes 1).
    store.armPatchIfNameMatched("outer.lua", 0);
    // Inner chunk arms one rule at depth 1.
    store.armPatchIfNameMatched("INNER.LUA", 1);
    // Simulate a deeper chunk armed at depth 2 whose pcall never drained cleanly.
    store.armPatchIfNameMatched("orphan.lua", 2);

    // Inner pcall returns to depth 1: stale depth 2 must be discarded, depth 0 untouched.
    auto inner = store.takePatchesForDepth(1);
    require(inner.size() == 1 && inner[0].source == "inner1()",
            "depth 1 unwinds stale depth 2 and returns only depth 1 rules");

    // Outer pcall returns to depth 0: both outer rules must remain intact and ordered.
    auto outer = store.takePatchesForDepth(0);
    require(outer.size() == 2, "inner depth never clobbers outer armed rules");
    require(outer[0].source == "outer1()" && outer[1].source == "outer2()",
            "outer armed rules execute in registration order");

    // Another error/unmatched unwind at depth 0 returns nothing and discards deeper leftovers.
    store.armPatchIfNameMatched("orphan.lua", 3);
    require(store.takePatchesForDepth(0).empty(), "taking depth 0 discards orphaned deeper entries");
    require(store.takePatchesForDepth(3).empty(), "discarded deeper entries do not leak later");
}

void testChunkPatchContentMatchingStaysCaseSensitive()
{
    ChunkPatchStore store;
    store.registerChunkPatch("ActorList", "hit()", "case-sensitive");
    const char* lowerChunk = "local actorlist = {}";
    store.armPatchIfMatched(lowerChunk, std::strlen(lowerChunk), 0);
    require(store.takePatchesForDepth(0).empty(),
            "content-based patchChunk matching remains case-sensitive");
}

} // namespace

int main()
{
    testNormalizeChunkName();
    testCaseInsensitiveNamedMatching();
    testContentAndNamedRulesChainWithoutOverwrite();
    testMergedTakePatchForDepthPreservesOrder();
    testNestedDepthIsolationAndUnwinding();
    testChunkPatchContentMatchingStaysCaseSensitive();

    std::cout << "[OK] test_chunk_patches: " << g_checks << " checks passed." << std::endl;
    return 0;
}
