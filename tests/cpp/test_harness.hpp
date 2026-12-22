/*
** CrabeLoader
** File description:
** Minimal header-only test assertion helper shared by CrabeLoader C++ unit tests.
** Replaces duplicated require() and global counter boilerplate across tests/cpp/.
** Introduces zero external dependencies while producing consistent failure diagnostics.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_TESTS_TEST_HARNESS_HPP_
#define CRABELOADER_TESTS_TEST_HARNESS_HPP_

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace crabe::testing {

class TestContext final {
public:
    void require(bool condition, std::string_view description)
    {
        ++_checkCount;
        if (!condition) {
            std::fprintf(stderr, "[FAILED] %.*s\n",
                         static_cast<int>(description.size()), description.data());
            std::exit(1);
        }
    }

    [[nodiscard]] int checkCount() const noexcept { return _checkCount; }

    int printPass(std::string_view suiteName) const
    {
        std::printf("[PASS] %.*s (%d checks)\n",
                    static_cast<int>(suiteName.size()), suiteName.data(), _checkCount);
        return 0;
    }

private:
    int _checkCount{0};
};

inline TestContext& defaultContext() noexcept
{
    static TestContext context;
    return context;
}

inline void require(bool condition, std::string_view description)
{
    defaultContext().require(condition, description);
}

inline int printPass(std::string_view suiteName)
{
    return defaultContext().printPass(suiteName);
}

} // namespace crabe::testing

#endif // CRABELOADER_TESTS_TEST_HARNESS_HPP_
