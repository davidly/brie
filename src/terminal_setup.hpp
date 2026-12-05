#pragma once

#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>

namespace brie {
// CoreFoundation's preferences API talks to cfprefsd rather than editing a live
// preferences plist behind its back. Every object below owns one CF reference.
template<class T> class CFRef {
    T value_;
public:
    explicit CFRef(T value) : value_(value) {}
    ~CFRef() { if (value_) CFRelease(value_); }
    CFRef(const CFRef&) = delete;
    CFRef& operator=(const CFRef&) = delete;
    T get() const { return value_; }
};

inline CFStringRef cf_string(const std::string& text) {
    auto value = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(text.data()),
        static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false);
    if (!value) throw std::runtime_error("Profile name must be valid UTF-8");
    return value;
}

inline std::string cf_text(CFStringRef text) {
    auto capacity = CFStringGetMaximumSizeForEncoding(CFStringGetLength(text),
                                                     kCFStringEncodingUTF8) + 1;
    std::string result(static_cast<size_t>(capacity), '\0');
    if (!CFStringGetCString(text, result.data(), capacity, kCFStringEncodingUTF8))
        throw std::runtime_error("Cannot decode Terminal profile name");
    result.resize(std::char_traits<char>::length(result.c_str()));
    return result;
}

// Return a copy so neither the original profile nor other profiles are mutated.
// Kept separate from persistence so tests never touch a user's preferences.
inline CFMutableDictionaryRef profiles_with_meta(CFDictionaryRef profiles,
                                                CFStringRef name) {
    auto value = CFDictionaryGetValue(profiles, name);
    if (!value || CFGetTypeID(value) != CFDictionaryGetTypeID())
        throw std::runtime_error("Terminal profile does not exist: " + cf_text(name));
    CFRef<CFMutableDictionaryRef> profile(CFDictionaryCreateMutableCopy(
        kCFAllocatorDefault, 0, static_cast<CFDictionaryRef>(value)));
    CFDictionarySetValue(profile.get(), CFSTR("useOptionAsMetaKey"), kCFBooleanTrue);
    auto result = CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, profiles);
    CFDictionarySetValue(result, name, profile.get());
    return result;
}

inline int setup_terminal(const std::optional<std::string>& requested) {
    const auto domain = CFSTR("com.apple.Terminal");
    if (!CFPreferencesAppSynchronize(domain))
        throw std::runtime_error("Cannot read Terminal.app preferences");
    CFRef<CFPropertyListRef> profiles(CFPreferencesCopyAppValue(
        CFSTR("Window Settings"), domain));
    if (!profiles.get() || CFGetTypeID(profiles.get()) != CFDictionaryGetTypeID())
        throw std::runtime_error("No Terminal.app profiles found. Open Terminal.app once first.");

    CFRef<CFPropertyListRef> default_name(CFPreferencesCopyAppValue(
        CFSTR("Default Window Settings"), domain));
    // A named profile avoids assuming the current tab uses the default profile.
    CFRef<CFStringRef> explicit_name(requested ? cf_string(*requested) : nullptr);
    CFStringRef name = explicit_name.get();
    if (!name) {
        if (!default_name.get() || CFGetTypeID(default_name.get()) != CFStringGetTypeID())
            throw std::runtime_error("Cannot identify the default Terminal profile. "
                                     "Use brie --setup-terminal 'Profile Name'.");
        name = static_cast<CFStringRef>(default_name.get());
    }
    CFRef<CFMutableDictionaryRef> updated(profiles_with_meta(
        static_cast<CFDictionaryRef>(profiles.get()), name));
    auto original_profile = static_cast<CFDictionaryRef>(CFDictionaryGetValue(
        static_cast<CFDictionaryRef>(profiles.get()), name));
    auto original = CFDictionaryGetValue(original_profile, CFSTR("useOptionAsMetaKey"));
    if (original && CFEqual(original, kCFBooleanTrue)) {
        std::cout << "Option as Meta is already enabled for Terminal.app profile '"
                  << cf_text(name) << "'.\n";
    } else {
        CFPreferencesSetAppValue(CFSTR("Window Settings"), updated.get(), domain);
        if (!CFPreferencesAppSynchronize(domain))
            throw std::runtime_error("Cannot save Terminal.app preferences");
        std::cout << "Enabled Option as Meta for Terminal.app profile '"
                  << cf_text(name) << "'.\n";
    }
    std::cout << "Quit Terminal.app (Cmd+Q) and reopen it to load the setting.\n"
                 "This applies to all tabs using that profile, including outside Brie.\n"
                 "To undo, uncheck Use Option as Meta key in that profile's Keyboard settings.\n";
    return 0;
}
} // namespace brie
#else
namespace brie {
inline int setup_terminal(const std::optional<std::string>&) {
    std::cerr << "brie: --setup-terminal supports macOS Terminal.app only.\n";
    return 1;
}
}
#endif
