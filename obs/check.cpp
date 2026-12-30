#include "dock.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    const bool offline = argc == 3;
    for (int cycle = 0; cycle < 2; ++cycle) {
        assert(blood_thread_enter() == 0);
        auto id = dock_create();
        if (!id) fprintf(stderr, "create trap %d %s\n", blood_last_trap_code(), blood_last_trap_msg());
        assert(id && dock_resources(id, reinterpret_cast<uint8_t *>(argv[1]), strlen(argv[1])) == 1);
        for (int scale : {1, 2, 1}) {
            int width = scale == 1 ? 360 : 440;
            constexpr int height = 420;
            std::vector<uint8_t> buf(width * height * scale * scale * 4);
            auto step = [&] {
                int r = dock_frame(id, width, height, scale, buf.data(), buf.size());
                if (r < 0 || blood_last_trap_code())
                    fprintf(stderr, "frame %d trap %d %s\n", r, blood_last_trap_code(), blood_last_trap_msg());
                assert(!blood_last_trap_code() && r >= 0);
                return r;
            };
            assert(step() == 1);
            for (int i = 0; i < 30; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(12));
                step();
            }
            // Require both a background and foreground ink, ignoring alpha.
            int lo = 255, hi = 0;
            for (size_t i = 0; i < buf.size(); i += 4) {
                lo = std::min(lo, int(buf[i]));
                hi = std::max(hi, int(buf[i]));
            }
            assert(hi - lo > 40);
            assert(step() == 0 || step() == 0);
            if (!offline && cycle == 0 && scale == 2) {
                auto before = buf;
                assert(dock_event(id, 7, 0, 1, 0) == 1);
                for (auto e : {1, 2, 3}) assert(dock_event(id, e, 256, 70, height - 31) == 1);
                step();
                for (char ch : {'h', 'i'}) assert(dock_event(id, 6, 0, ch, 0) == 1);
                assert(step() == 1 && before != buf);
                assert(dock_event(id, 5, 0, 0x01000004, 1) == 1);
                step();
                dock_event(id, 4, 0, 0, 120);
                dock_event(id, 7, 0, 0, 0);
                step();
            }
            printf("cycle %d BGRA %dx%d @%dx rendered and idle\n", cycle, width, height, scale);
        }
        assert(dock_user_open(id) == 0);
        std::vector<uint8_t> user_buf(180 * 300 * 4);
        assert(dock_user_frame(id, 180, 300, 1, user_buf.data(), user_buf.size()) == 0);
        assert(dock_user_event(id, 7, 0, 1, 0) == 1);
        assert(dock_user_close(id) == 0);
        dock_destroy(id);
        if (blood_last_trap_code()) fprintf(stderr, "destroy: %s\n", blood_last_trap_msg());
        assert(!blood_last_trap_code());
        blood_thread_leave();
    }
}
