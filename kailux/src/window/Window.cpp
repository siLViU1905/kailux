#include "Window.h"

#include <stdexcept>
#include "../Log.h"

namespace kailux
{
    Window::Window() : mWindowHandle(nullptr), mFramebufferResized(false)
    {
    }

    Window::Window(Window &&other) noexcept : mWindowHandle(other.mWindowHandle),
                                              mFramebufferResized(other.mFramebufferResized),
                                              mEventQueue(std::move(other.mEventQueue))
    {
        other.mWindowHandle = nullptr;
        other.mFramebufferResized = false;
        UpdateUserPointer();
    }

    Window &Window::operator=(Window &&other) noexcept
    {
        if (this != &other)
        {
            mWindowHandle = other.mWindowHandle;
            mFramebufferResized = other.mFramebufferResized;
            mEventQueue = std::move(other.mEventQueue);

            other.mWindowHandle = nullptr;
            other.mFramebufferResized = false;
            UpdateUserPointer();
        }
        return *this;
    }

    Window::~Window()
    {
        if (mWindowHandle)
        {
            glfwDestroyWindow(mWindowHandle);
            glfwTerminate();
        }
    }

    GLFWwindow *Window::GetGlfwWindow()
    {
        return mWindowHandle;
    }

    InputSource Window::GetInputSource()
    {
        return {mWindowHandle};
    }

    InputSource Window::GetInputSource() const
    {
        return {mWindowHandle};
    }

    void Window::InitGlfw()
    {
        if (!glfwInit())
            throw std::runtime_error("Failed to init GLFW");

        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    }

    void Window::CreateWindow(int width, int height, std::string_view title)
    {
        mWindowHandle = glfwCreateWindow(width, height, title.data(), nullptr, nullptr);
        if (!mWindowHandle)
        {
            glfwTerminate();
            throw std::runtime_error("Failed to create GLFW window");
        }
    }

    void Window::SetCallbacks() const
    {
        glfwSetFramebufferSizeCallback(mWindowHandle, glfw_framebuffer_callback);
        glfwSetKeyCallback(mWindowHandle, glfw_key_callback);
        glfwSetMouseButtonCallback(mWindowHandle, glfw_button_callback);
        glfwSetScrollCallback(mWindowHandle, glfw_scroll_callback);
    }

    Window Window::create(int width, int height, std::string_view title)
    {
        log::console.Debug("window: creating");
        Window window;

        window.InitGlfw();
        log::console.Debug("window: glfw initialized");

        window.CreateWindow(width, height, title);
        log::console.Debug("window: window created");

        window.UpdateUserPointer();
        window.SetCallbacks();
        log::console.Debug("window: callbacks set");

        return window;
    }

    void Window::UpdateUserPointer()
    {
        if (mWindowHandle)
            glfwSetWindowUserPointer(mWindowHandle, this);
    }

    void Window::Close()
    {
        glfwSetWindowShouldClose(mWindowHandle, true);
    }

    bool Window::WasResized()
    {
        bool temp = mFramebufferResized;

        mFramebufferResized = false;

        return temp;
    }

    void Window::Maximize()
    {
        glfwMaximizeWindow(mWindowHandle);
    }

    void Window::Restore()
    {
        glfwRestoreWindow(mWindowHandle);
    }

    void Window::Resize(int width, int height)
    {
        glfwSetWindowSize(mWindowHandle, width, height);
    }

    void Window::PollEvents() const
    {
        glfwPollEvents();
    }

    void Window::WaitForEvents() const
    {
        glfwWaitEvents();
    }

    std::optional<Event> Window::GetEvent()
    {
        if (!mEventQueue.empty())
        {
            auto event = mEventQueue.front();
            mEventQueue.pop();
            return {event};
        }
        return std::nullopt;
    }

    void Window::glfw_framebuffer_callback(GLFWwindow *window, int width, int height)
    {
        auto *self = static_cast<Window *>(glfwGetWindowUserPointer(window));
        self->mFramebufferResized = true;
    }

    void Window::glfw_key_callback(GLFWwindow *window, int key, int scancode, int action, int mods)
    {
        auto *self = static_cast<Window *>(glfwGetWindowUserPointer(window));

        Key kKey = static_cast<Key>(key);
        KeyAction kAct = static_cast<KeyAction>(action);
        KeyMods kMods = static_cast<KeyMods>(mods);

        switch (kAct)
        {
            case KeyAction::Release:
                self->mEventQueue.push(KeyReleased(kKey, scancode, kMods));
                break;
            case KeyAction::Press:
                self->mEventQueue.push(KeyPressed(kKey, scancode, kMods));
                break;
            case KeyAction::Repeat:
                self->mEventQueue.push(KeyRepeated(kKey, scancode, kMods));
                break;
            default: ;
        }
    }

    void Window::glfw_button_callback(GLFWwindow *window, int button, int action, int mods)
    {
        auto *self = static_cast<Window *>(glfwGetWindowUserPointer(window));

        MouseButton mBtn = static_cast<MouseButton>(button);
        MouseAction mAct = static_cast<MouseAction>(action);
        MouseMods mMods = static_cast<MouseMods>(mods);

        switch (mAct)
        {
            case MouseAction::Release:
                self->mEventQueue.push(ButtonReleased(mBtn, mMods));
                break;
            case MouseAction::Press:
                self->mEventQueue.push(ButtonPressed(mBtn, mMods));
                break;
            default: ;
        }
    }

    void Window::glfw_scroll_callback(GLFWwindow *window, double xOffset, double yOffset)
    {
        auto* self{static_cast<Window*>(glfwGetWindowUserPointer(window))};
        self->mEventQueue.push(MouseScrolled{xOffset, yOffset});
    }
}
