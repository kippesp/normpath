#ifndef NP_CLIPBOARD_MACOS_PRIVATE_H
#define NP_CLIPBOARD_MACOS_PRIVATE_H

#import <AppKit/NSPasteboard.h>

#include <expected>
#include <string_view>

@protocol NpPasteboardPublishing
- (NSInteger)declareTypes:(NSArray<NSPasteboardType>*)a_types owner:(id)a_owner;
- (BOOL)setString:(NSString*)a_text forType:(NSPasteboardType)a_type;
@end

namespace np {

// The pasteboard object implements the declaration and string-write selectors.
[[nodiscard]] std::expected<void, std::string_view> publishPasteboardString(
    id<NpPasteboardPublishing> a_pasteboard, NSString* a_text);

}  // namespace np

#endif  // NP_CLIPBOARD_MACOS_PRIVATE_H
