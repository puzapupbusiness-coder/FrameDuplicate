// Runs the real updater against a small local server: tools/update_test.sh
#include "app/Updater.h"

#include <cstdio>
#include <cstring>

static UpdateInfo Wait(Updater& u) {
    for (int i = 0; i < 600; i++) {
        const UpdateInfo n = u.Get();
        if (n.state != UpdateState::Checking && n.state != UpdateState::Downloading) return n;
        Sleep(50);
    }
    return u.Get();
}

int main(int argc, char** argv) {
    // The same program plays the new version: started by the updater, it tidies up and leaves a note
    if (argc == 3 && !strcmp(argv[1], "--after-update")) {
        Updater::FinishUpdate(DWORD(atoi(argv[2])));
        Updater::FinishUpdate(0);
        if (FILE* f = fopen("updated.txt", "w")) {
            fputs("new version runs\n", f);
            fclose(f);
        }
        return 0;
    }
    if (Updater::Newer("4.9", "4.36") || !Updater::Newer("4.36", "4.9") || !Updater::Newer("5", "4.36") || !Updater::Newer("4.36.1", "4.36") ||
        Updater::Newer("4.36", "4.36") || Updater::Newer("x", "4.36") || Updater::Newer("", "4.36")) {
        puts("FAIL version order");
        return 1;
    }
    Updater u(argv[1], argv[2]);
    u.Check(true);
    UpdateInfo i = Wait(u);
    printf("check: state %d version %s\n", int(i.state), i.version.c_str());
    if (i.state != UpdateState::Available) return 2;
    u.Download();
    i = Wait(u);
    printf("download: state %d, %d%%\n", int(i.state), i.percent);
    if (i.state != UpdateState::Ready) return 3;
    if (!u.Swap() || !u.Relaunch()) return 4;
    puts("swapped and started");
    return 0;
}
