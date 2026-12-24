/**
 * @file analyze_camera_run.c
 * @brief Command line entry of the camera run analysis.
 *
 *     analyze_camera_run still_cam1.csv squat_cam1.csv --from 5 --to 58 --markdown
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "camera_run.h"
#include "tool_util.h"

int main(int argc, char **argv)
{
    tool_utf8_arguments(&argc, &argv);
    return camera_run_main(argc, argv, stdout, stderr);
}
