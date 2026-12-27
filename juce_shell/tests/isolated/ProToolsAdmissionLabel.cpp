#include "../../src/signal/ProToolsAdmissionLabel.h"
using hypha::signal_product::proToolsAaxDiagnostic;
static_assert(proToolsAaxDiagnostic(3, "pro tools") && proToolsAaxDiagnostic(3,"protools"));
static_assert(!proToolsAaxDiagnostic(1,"pro tools") && !proToolsAaxDiagnostic(2,"protools"));
static_assert(!proToolsAaxDiagnostic(3,"pro tools helper") && !proToolsAaxDiagnostic(3,"protools64"));
static_assert(!proToolsAaxDiagnostic(3,"") && !proToolsAaxDiagnostic(0,"pro tools"));
int main() {}
