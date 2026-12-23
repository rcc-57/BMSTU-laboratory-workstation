/* Platform/render loop adapted from backend_test/example_glfw_opengl3/main.c. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "cimgui_impl.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GL/gl.h>
#include <stdio.h>
#include <string.h>
#include "instrument_ui.h"

static void glfw_error(int code, const char *description)
{
    fprintf(stderr, "GLFW error %d: %s\n", code, description);
}

int main(int argc, char **argv)
{
    bool smoke_test = argc > 1 && strcmp(argv[1], "--smoke-test") == 0;
    int arg = smoke_test ? 2 : 1;
    const char *comparison_port = NULL;
    bool demo = argc == arg + 1 && strcmp(argv[arg], "--demo") == 0;
    bool itech = argc == arg + 1 && strcmp(argv[arg], "--itech") == 0;
    if (demo || itech) ++arg;
    if (argc == arg + 2 && strcmp(argv[arg], "--compare-display") == 0) {
        comparison_port = argv[arg + 1];
        arg += 2;
    }
    if (argc != arg) {
        fprintf(stderr, "Usage: %s [--smoke-test] [--demo | --itech | --compare-display COM3]\n", argv[0]);
        return 1;
    }
    glfwSetErrorCallback(glfw_error);
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    const char *title = comparison_port ? "AKIP-2205 - Display Comparison" : "Лабораторный стенд";
    int window_width = comparison_port ? 560 : 1080;
    int window_height = comparison_port ? 250 : 790;
    int work_x = 0, work_y = 0, work_width = 0, work_height = 0;
    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    if (monitor) {
        glfwGetMonitorWorkarea(monitor, &work_x, &work_y, &work_width, &work_height);
        if (work_width > 80 && window_width > work_width - 60) window_width = work_width - 60;
        if (work_height > 110 && window_height > work_height - 90) window_height = work_height - 90;
    }
    GLFWwindow *window = glfwCreateWindow(window_width, window_height, title, NULL, NULL);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    if (work_width > 0 && work_height > 0)
        glfwSetWindowPos(window, work_x + (work_width - window_width) / 2,
                         work_y + (work_height - window_height) / 2);
    int min_width = comparison_port ? 400 : 760;
    int min_height = comparison_port ? 200 : 520;
    glfwSetWindowSizeLimits(window, window_width < min_width ? window_width : min_width,
                            window_height < min_height ? window_height : min_height,
                            GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    printf("OpenGL: %s\n", (const char *)glGetString(GL_VERSION));

    igCreateContext(NULL);
    ImGuiIO *io = igGetIO_Nil();
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io->IniFilename = NULL;
    igStyleColorsDark(NULL);
    char font_path[MAX_PATH];
    UINT windows_length = GetWindowsDirectoryA(font_path, MAX_PATH);
    const char font_suffix[] = "\\Fonts\\segoeui.ttf";
    if (windows_length && windows_length + sizeof(font_suffix) <= MAX_PATH) {
        memcpy(font_path + windows_length, font_suffix, sizeof(font_suffix));
        if (GetFileAttributesA(font_path) != INVALID_FILE_ATTRIBUTES)
            ImFontAtlas_AddFontFromFileTTF(io->Fonts, font_path, 17.0f, NULL, NULL);
    }
    instrument_ui_style();
    bool platform_ready = ImGui_ImplGlfw_InitForOpenGL(window, true);
    bool renderer_ready = platform_ready && ImGui_ImplOpenGL3_Init("#version 150");
    if (!renderer_ready) {
        fprintf(stderr, "GUI backend initialization failed\n");
        if (platform_ready) ImGui_ImplGlfw_Shutdown();
        igDestroyContext(NULL);
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    /* Static storage keeps history/log buffers off the limited Windows stack. */
    static InstrumentState instrument;
    AkipDevice *device = &instrument.device;
    if (comparison_port) {
        akip_device_init(device);
        if (!smoke_test) akip_device_connect(device, comparison_port, false, glfwGetTime());
    } else {
        instrument_ui_init(&instrument);
        instrument.open_demo = demo;
        instrument.open_source = itech;
        if (itech && !smoke_test) itech_connect(&instrument.itech, glfwGetTime());
    }
    unsigned frames = 0;
    int result = 0;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (glfwWindowShouldClose(window)) break;
        double now = glfwGetTime();
        AkipConnection before_tick = device->connection;
        akip_device_tick(device, now);
        if (comparison_port && before_tick == AKIP_CONNECTING && device->connection == AKIP_ONLINE)
            akip_device_start(device, now);
        if (!comparison_port) instrument_ui_tick(&instrument, now);
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        if (width == 0 || height == 0) {
            glfwWaitEventsTimeout(0.1);
            continue;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        igNewFrame();
        if (comparison_port) instrument_ui_draw_comparison(device, comparison_port, now);
        else instrument_ui_draw(&instrument, now);
        igRender();
        glViewport(0, 0, width, height);
        glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(igGetDrawData());
        if (smoke_test && (igGetDrawData()->TotalVtxCount == 0 || glGetError() != GL_NO_ERROR)) {
            fprintf(stderr, "Render smoke test failed\n");
            result = 1;
            break;
        }
        glfwSwapBuffers(window);
        ++frames;
        /* Exercise resize/event processing and the normal cleanup path.
         * This test never changes measurement state. */
        if (smoke_test && frames == 30)
            glfwSetWindowSize(window, comparison_port ? 480 : 800, comparison_port ? 230 : 820);
        if (smoke_test && demo && frames == 60) instrument.experiment_kind = 2;
        if (smoke_test && frames == 120) glfwSetWindowShouldClose(window, GLFW_TRUE);
    }
    bool thermal_was_running = instrument.thermal.running;
    thermal_stop(&instrument.thermal, &instrument.itech, &instrument.trace, glfwGetTime(), "Приложение закрывается.");
    if (thermal_was_running && instrument.itech.fault)
        MessageBoxW(NULL, L"Проверьте и выключите выход на панели источника.",
                    L"Останов теплового опыта", MB_OK | MB_ICONWARNING);
    gpd_disconnect(&instrument.source);
    itech_disconnect(&instrument.itech);
    akip_device_disconnect(device);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    igDestroyContext(NULL);
    glfwDestroyWindow(window);
    glfwTerminate();
    if (smoke_test && frames != 120) {
        fprintf(stderr, "Window check incomplete: rendered %u of 120 frames.\n", frames);
        return 1;
    }
    if (result == 0) printf("GUI closed cleanly after %u rendered frames.\n", frames);
    return result;
}
