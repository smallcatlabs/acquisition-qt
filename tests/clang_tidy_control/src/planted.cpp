// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2027 Tom Holz

// The control of .clang-tidy: every check listed there, broken once.
//
// No target compiles this file and the run over the tree does not read it.
// tests/clang_tidy_control.py hands it to clang-tidy and fails unless each
// check reports between its `// planted:` line and the next one. A check that
// has stopped seeing, by an option that matches nothing or a list that no
// longer names it, fails there and not silently on the tree. A check added to
// .clang-tidy without a plant here fails too (BUILD.md, "Static analysis").
//
// The file stands under a directory named src because some rules are about
// where a name may be written.

// clang-format off
// planted: modernize-deprecated-headers
#include <stdio.h>

#include <vector>
// planted: readability-duplicate-include
#include <vector>
// clang-format on

#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <QCoroTask>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSettings>

#include <spdlog/logger.h>

namespace planted {

    void use(const std::string &text);
    void useSize(std::size_t size);

    // planted: readability-identifier-naming
    void snake_case_name();

    // planted: readability-redundant-declaration
    void use(const std::string &text);

    // planted: readability-const-return-type
    const int constReturn()
    {
        return 1;
    }

    // planted: modernize-redundant-void-arg
    int voidArgument(void);

    // planted: modernize-use-using
    typedef int Number;

    // planted: modernize-unary-static-assert
    static_assert(sizeof(char) == 1, "");

    struct Widget
    {
        // planted: modernize-use-equals-default
        Widget() {}

        // planted: google-explicit-constructor
        Widget(int size);

        // planted: performance-noexcept-move-constructor
        Widget(Widget &&other);

        // planted: bugprone-undelegated-constructor
        Widget(int width, int height) { Widget(width * height); }

        int area() const
        {
            // planted: cppcoreguidelines-misleading-capture-default-by-value
            auto read = [=] { return m_size; };
            return read();
        }

        int m_size{0};
    };

    // planted: performance-noexcept-swap
    void swap(Widget &left, Widget &right);

    struct OutOfLine
    {
        // planted: performance-trivially-destructible
        ~OutOfLine();
        int m_value{0};
    };
    OutOfLine::~OutOfLine() = default;

    // planted: cppcoreguidelines-virtual-class-destructor
    struct Shape
    {
        virtual void refresh();
    };

    struct Circle : Shape
    {
        // planted: bugprone-virtual-near-miss
        void refresk();
        int m_radius{0};
    };

    void takeShape(Shape shape);
    void area(int width, double ratio);
    int add(int left, int right);
    QCoro::Task<> other();

    std::mutex g_mutex;

    QCoro::Task<> suspendsWithLock()
    {
        const std::lock_guard<std::mutex> lock(g_mutex);
        // planted: cppcoreguidelines-no-suspend-with-lock
        co_await other();
    }

    void capturingCoroutine(int count)
    {
        // planted: cppcoreguidelines-avoid-capturing-lambda-coroutines
        auto task = [count]() -> QCoro::Task<> {
            useSize(count);
            co_return;
        };
        task();
    }

    // planted: bugprone-move-forwarding-reference
    template<typename T>
    void forward(T &&value)
    {
        use(std::move(value));
    }

    // planted: modernize-use-constraints
    template<typename T>
    std::enable_if_t<std::is_integral_v<T>, int> constrained(T value)
    {
        return static_cast<int>(value);
    }

    // planted: cppcoreguidelines-rvalue-reference-param-not-moved
    void notMoved(std::string &&text)
    {
        use(text);
    }

    void rulesOfThisCode(QObject *object, spdlog::logger &logger)
    {
        // planted: custom-settings-through-appsettings
        const QSettings settings("settings.ini", QSettings::IniFormat);
        useSize(settings.allKeys().size());

        // planted: custom-one-access-manager
        QNetworkAccessManager manager;
        manager.clearAccessCache();

        // planted: custom-connect-by-function-pointer
        QObject::connect(object, SIGNAL(destroyed()), object, SLOT(deleteLater()));

        // planted: custom-sinks-are-read-only
        logger.sinks().clear();
    }

    void redundantBranch(bool on)
    {
        if (on) {
            // planted: bugprone-redundant-branch-condition
            if (on) {
                snake_case_name();
            }
        }
    }

    void statements(const std::string &text, const std::vector<std::string> &texts)
    {
        // planted: bugprone-dangling-handle
        const std::string_view view = std::string("gone");
        useSize(view.size());

        int i = 0;
        int j = 0;
        // planted: bugprone-infinite-loop
        while (i < 10) {
            ++j;
        }

        // planted: bugprone-sizeof-expression
        useSize(sizeof(sizeof(int)));

        // planted: bugprone-string-constructor
        const std::string swapped('x', 5);
        use(swapped);

        // planted: bugprone-swapped-arguments
        area(1.5, 2);

        // planted: bugprone-unused-return-value
        texts.empty();

        std::string moved = text;
        const std::string taker = std::move(moved);
        // planted: bugprone-use-after-move
        use(moved);
        use(taker);

        // planted: modernize-use-nullptr
        int *null = 0;

        // planted: modernize-make-unique
        const std::unique_ptr<int> unique(new int(1));

        // planted: modernize-make-shared
        const std::shared_ptr<Widget> shared(new Widget(2));

        // planted: modernize-use-starts-ends-with
        const bool starts = text.find("prefix") == 0;

        // planted: modernize-use-std-numbers
        const double pi = 3.141592653589793;

        // planted: modernize-type-traits
        const bool integral = std::is_integral<int>::value;

        // planted: modernize-avoid-bind
        auto bound = std::bind(add, 1, 2);

        // planted: modernize-use-bool-literals
        const bool literal = 1;

        // planted: performance-for-range-copy
        for (const std::string copy : texts) {
            use(copy);
        }

        const std::string fixed = "a";
        // planted: performance-move-const-arg
        const std::string constMoved = std::move(fixed);

        std::string joined;
        for (const std::string &each : texts) {
            // planted: performance-inefficient-string-concatenation
            joined = joined + each;
        }

        // planted: performance-prefer-single-char-overloads
        const auto at = text.find("a");

        // planted: performance-avoid-endl
        std::cout << text << std::endl;

        const std::set<int> numbers;
        // planted: readability-container-contains
        const bool holds = numbers.count(1) > 0;

        // planted: readability-container-size-empty
        const bool none = texts.size() == 0;

        // planted: readability-redundant-smartptr-get
        useSize(*unique.get());

        // planted: readability-redundant-string-cstr
        const std::string again(text.c_str());

        // planted: readability-reference-to-constructed-temporary
        const Widget &extended{2, 3};

        // planted: readability-string-compare
        const bool equal = text.compare(again) == 0;

        // planted: readability-delete-null-pointer
        if (null) {
            delete null;
        }

        Circle circle;
        // planted: cppcoreguidelines-slicing
        takeShape(circle);

        const int *fixedNumber = &j;
        // planted: cppcoreguidelines-pro-type-cstyle-cast
        int *cStyle = (int *) fixedNumber;

        // planted: cppcoreguidelines-pro-type-const-cast
        int *constCast = const_cast<int *>(fixedNumber);

        // planted: cppcoreguidelines-avoid-goto
    again:
        ++i;
        if (i < 3) {
            goto again;
        }

        useSize(starts + integral + literal + holds + none + equal + at);
        useSize(static_cast<std::size_t>(pi) + unique.get()[0] + bound() + constMoved.size()
                + joined.size() + shared->area() + extended.area() + *cStyle + *constCast);
    }

} // namespace planted
