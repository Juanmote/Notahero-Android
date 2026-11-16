#include "shim.h"
#include <unistd.h>
#include <stdlib.h>
extern const char *rt_binary_path;
int main(int argc, char **argv) {
    if (getenv("NAH_GAMEDIR")) chdir(getenv("NAH_GAMEDIR"));
    rt_init_image();
    return rt_run_main(argc, argv);
}
