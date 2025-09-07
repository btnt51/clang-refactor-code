#include "clang/ASTMatchers/ASTMatchers.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Tooling/Tooling.h"
#include "clang/Rewrite/Core/Rewriter.h"

#include <unordered_set>

#include "RefactorTool.h"

using namespace clang;
using namespace clang::ast_matchers;
using namespace clang::tooling;


void RefactorHandler::run(const MatchFinder::MatchResult &Result) {
    auto& Diag = Result.Context->getDiagnostics();
    auto& SM = *Result.SourceManager; // Получаем SourceManager для проверки isInMainFile
    
    if (const auto *Dtor = Result.Nodes.getNodeAs<CXXDestructorDecl>("nonVirtualDtor")) {
        handle_nv_dtor(Dtor, Diag, SM);
    }

    if (const auto *Method = Result.Nodes.getNodeAs<CXXMethodDecl>("missingOverride");
        Method && Method->size_overridden_methods() > 0 && !Method->hasAttr<OverrideAttr>()) {
        handle_miss_override(Method, Diag, SM);
    }

    if (const auto *LoopVar = Result.Nodes.getNodeAs<VarDecl>("loopVar")) {
        handle_crange_for(LoopVar, Diag, SM);
    }
}

RefactorHandler::~RefactorHandler() = default;

void RefactorHandler::handle_nv_dtor(const CXXDestructorDecl *Dtor,
                                     DiagnosticsEngine &Diag,
                                     SourceManager &SM) {
    const auto location = SM.getFileLoc(Dtor->getLocation());
    if (!location.isValid() || !SM.isInMainFile(location)) return;
    if (const auto key = SM.getFileOffset(location); virtualDtorLocations.insert(key).second) {
        this->Rewrite.InsertTextBefore(location, "virtual ");
        if (not Diag.getClient())
            return;
        const unsigned DiagID = Diag.getCustomDiagID(
                DiagnosticsEngine::Remark,
                "Объявлен деструктор"
            );
        Diag.Report(location, DiagID);
    }
}

void RefactorHandler::handle_miss_override(const CXXMethodDecl *Method,
                            DiagnosticsEngine &Diag,
                            SourceManager &SM) {
    const auto location = SM.getFileLoc(Method->getTypeSpecEndLoc());
    if (!location.isValid() || !SM.isInMainFile(location)) return;
    if (const auto key = SM.getFileOffset(location); overrideMethodLocations.insert(key).second) {
        Rewrite.InsertTextAfterToken(location, " override");
        if (not Diag.getClient())
            return;

        const unsigned DiagID = Diag.getCustomDiagID(
                DiagnosticsEngine::Remark,
                "Объявлен метод"
            );

        Diag.Report(location, DiagID);
    }
}

void RefactorHandler::handle_crange_for(const VarDecl *LoopVar,
                                        DiagnosticsEngine &Diag,
                                        SourceManager &SM){

    const auto location = SM.getFileLoc(LoopVar->getLocation());
    if (!location.isValid() || !SM.isInMainFile(location)) return;
    if (const auto key = SM.getFileOffset(location); forRangeVarLocations.insert(key).second) {
        Rewrite.InsertTextBefore(location, "&");

        if (not Diag.getClient())
            return;

        const unsigned DiagID = Diag.getCustomDiagID(
                DiagnosticsEngine::Remark,
                "Объявлена переменная"
            );

        Diag.Report(location, DiagID);
    }
}

auto NvDtorMatcher()
{
    return cxxRecordDecl(isExpansionInMainFile(),
        hasAnyBase(hasType(
            cxxRecordDecl(has(
                cxxDestructorDecl(unless(isVirtual()), unless(isImplicit())).bind("nonVirtualDtor"))))));
}

auto NoOverrideMatcher()
{
    return cxxMethodDecl(isExpansionInMainFile(), unless(cxxDestructorDecl()),
        isOverride(), unless(hasAttr(attr::Override)), unless(isImplicit())).bind("missingOverride");
}

auto NoRefConstVarInRangeLoopMatcher()
{
    return cxxForRangeStmt(isExpansionInMainFile(),
        hasLoopVariable(varDecl(
            hasType(qualType(
                (isConstQualified(), unless(referenceType())), unless(builtinType())))).bind("loopVar")));
}

// Конструктор принимает Rewriter для изменения кода.
ComplexConsumer::ComplexConsumer(Rewriter &Rewrite) : Handler(Rewrite) {
    // Создаем MatchFinder и добавляем матчеры.
    Finder.addMatcher(NvDtorMatcher(), &Handler);
    Finder.addMatcher(NoOverrideMatcher(), &Handler);
    Finder.addMatcher(NoRefConstVarInRangeLoopMatcher(), &Handler);
}

// Метод HandleTranslationUnit вызывается для каждого файла.
void ComplexConsumer::HandleTranslationUnit(ASTContext &Context) {
    Finder.matchAST(Context);
}

ComplexConsumer::~ComplexConsumer() = default;

std::unique_ptr<ASTConsumer> CodeRefactorAction::CreateASTConsumer(CompilerInstance &CI,
                                                StringRef file) {
    RewriterForCodeRefactor.setSourceMgr(CI.getSourceManager(), CI.getLangOpts());
    return std::make_unique<ComplexConsumer>(
        RewriterForCodeRefactor);
}

bool CodeRefactorAction::BeginSourceFileAction( CompilerInstance &CI) {
    RewriterForCodeRefactor.setSourceMgr(CI.getSourceManager(),
                                            CI.getLangOpts());
    return true;
}

void CodeRefactorAction::EndSourceFileAction() {
    if (RewriterForCodeRefactor.overwriteChangedFiles()) {
        llvm::errs() << "Error applying changes to files.\n";
    }
}

