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
    if (argc == arg + 2 && strcmp(argv[arg], "--compare-display") == 0) {
        comparison_port = argv[arg + 1];
        arg += 2;
    }
    if (argc != arg) {
        fprintf(stderr, "Usage: %s [--smoke-test] [--compare-display COM3]\n", argv[0]);
        return 1;
    }
    glfwSetErrorCallback(glfw_error);
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    const char *title = comparison_port ? "AKIP-2205 - Display Comparison" : "Measurement Instrument Control";
    GLFWwindow *window = glfwCreateWindow(comparison_port ? 560 : 1000, comparison_port ? 250 : 920,
                                         title, NULL, NULL);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    glfwSetWindowSizeLimits(window, comparison_port ? 400 : 760, comparison_port ? 200 : 780,
                            GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    printf("OpenGL: %s\n", (const char *)glGetString(GL_VERSION));

    igCreateContext(NULL);
    ImGuiIO *io = igGetIO_Nil();
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io->IniFilename = NULL;
    igStyleColorsDark(NULL);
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
    } else instrument_ui_init(&instrument);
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
        if (smoke_test && frames == 120) glfwSetWindowShouldClose(window, GLFW_TRUE);
    }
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
