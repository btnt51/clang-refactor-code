#include <gtest/gtest.h>
#include <string>
#include <memory>

#include "clang/Tooling/Tooling.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Rewrite/Core/Rewriter.h"
#include "../include/RefactorTool.h"

using namespace clang;
using namespace clang::tooling;


static std::string run_refactor_on_code(llvm::StringRef code,
                                        llvm::ArrayRef<std::string> args = {"-std=c++20", "-xc++"}) {
    auto AST = buildASTFromCodeWithArgs(code, args);
    if (!AST) return {};

    auto &Ctx = AST->getASTContext();
    auto &SM  = Ctx.getSourceManager();
    Rewriter R(SM, Ctx.getLangOpts());
    auto DiagOpts = std::make_unique<clang::DiagnosticOptions>();
    auto Printer = std::make_unique<clang::IgnoringDiagConsumer>();
    Ctx.getDiagnostics().setClient(Printer.release(), true);

    ComplexConsumer consumer(R);
    consumer.HandleTranslationUnit(Ctx);


    if (const auto *Buf = R.getRewriteBufferFor(SM.getMainFileID())) {
        return std::string(Buf->begin(), Buf->end());
    }
    return code.str();
}

TEST(NvDtorRefactor, AddsVirtualToNonVirtualBaseDtor) {
    const char* in = R"cpp(
struct B {
    ~B() {}       // сюда должны вставить 'virtual '
};
struct D : B {};
int main() { return 0; }
)cpp";

    const char* expected = R"cpp(
struct B {
    virtual ~B() {}       // сюда должны вставить 'virtual '
};
struct D : B {};
int main() { return 0; }
)cpp";

    EXPECT_EQ(run_refactor_on_code(in), expected);
}

TEST(NvDtorRefactor, AddsVirtualToDefaultedDtor) {
    const char* in = R"cpp(
struct B2 {
    ~B2() = default;   // ожидаем 'virtual '
};
struct D2 : B2 {};
)cpp";

    const char* expected = R"cpp(
struct B2 {
    virtual ~B2() = default;   // ожидаем 'virtual '
};
struct D2 : B2 {};
)cpp";

    EXPECT_EQ(run_refactor_on_code(in), expected);
}

TEST(NvDtorRefactor, DoesNotDuplicateVirtual) {
    const char* in = R"cpp(
struct B3 {
    virtual ~B3() {}
};
struct D3 : B3 {};
)cpp";

    EXPECT_EQ(run_refactor_on_code(in), in);
}

TEST(MissingOverrideRefactor, AddsOverrideForOverridingMethod) {
    const char* in = R"cpp(
struct B {
    virtual int f(int) { return 0; }
};
struct D : B {
    int f(int) { return 1; }  // ожидаем ' override'
};
)cpp";

    const char* expected = R"cpp(
struct B {
    virtual int f(int) { return 0; }
};
struct D : B {
    int f(int) override { return 1; }  // ожидаем ' override'
};
)cpp";

    EXPECT_EQ(run_refactor_on_code(in), expected);
}

TEST(MissingOverrideRefactor, KeepsWhenAlreadyHasOverride) {
    const char* in = R"cpp(
struct B {
    virtual void g() {}
};
struct D : B {
    void g() override {}
};
)cpp";
    EXPECT_EQ(run_refactor_on_code(in), in);
}

TEST(MissingOverrideRefactor, IgnoresDestructor) {
    const char* in = R"cpp(
struct B {
    virtual ~B() {}
};
struct D : B {
    ~D() {}  // не должен получать 'override'
};
)cpp";
    EXPECT_EQ(run_refactor_on_code(in), in);
}

TEST(ForRangeRefRefactor, AddsAmpersandForNonBuiltin) {
    const char* in = R"cpp(
#include <vector>
struct T { int x; };
int main() {
    std::vector<T> v;
    for (T item : v) { (void)item.x; }   // ожидаем '&' перед item
}
)cpp";

    const char* expected = R"cpp(
#include <vector>
struct T { int x; };
int main() {
    std::vector<T> v;
    for (T &item : v) { (void)item.x; }   // ожидаем '&' перед item
}
)cpp";

    EXPECT_EQ(run_refactor_on_code(in), expected);
}

TEST(ForRangeRefRefactor, KeepsWhenAlreadyReferenceOrConstRef) {
    const char* in = R"cpp(
#include <vector>
struct T { int x; };
int main() {
    std::vector<T> v;
    for (T& item : v) { (void)item.x; }
    for (const T& item2 : v) { (void)item2.x; }
}
)cpp";
    EXPECT_EQ(run_refactor_on_code(in), in);
}

TEST(ForRangeRefRefactor, IgnoresBuiltinTypes) {
    const char* in = R"cpp(
#include <vector>
int main() {
    std::vector<int> v;
    for (int x : v) { (void)x; }  // не должен меняться
}
)cpp";
    EXPECT_EQ(run_refactor_on_code(in), in);
}
