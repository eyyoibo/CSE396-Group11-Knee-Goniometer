/**
 * @file analyze_static_holds.c
 * @brief Command line entry of the static-hold accuracy analysis.
 *
 *     analyze_static_holds trial.csv --ref 0 30 60 90 --plot trial.png
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "static_holds.h"
#include "tool_util.h"

int main(int argc, char **argv)
{
    tool_utf8_arguments(&argc, &argv);
    return static_holds_main(argc, argv, stdout, stderr);
}
