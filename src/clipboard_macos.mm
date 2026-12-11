#include "clipboard.h"

#include "clipboard_macos_private.h"

#import <AppKit/NSPasteboard.h>
#import <Foundation/NSArray.h>
#import <Foundation/NSException.h>
#import <Foundation/NSString.h>

#include <expected>
#include <new>
#include <string_view>

// AppKit supplies the selectors. This declaration supplies their static type
// for the private operation. Neither path queries protocol conformance.
@interface NSPasteboard (NpPasteboardPublishing) <NpPasteboardPublishing>
@end

namespace np {
namespace {

std::expected<NSString*, std::string_view> makePasteboardString(std::string_view a_text)
{
  @try
  {
    NSString* const k_text = [[[NSString alloc] initWithBytes:a_text.data()
                                                       length:a_text.size()
                                                     encoding:NSUTF8StringEncoding] autorelease];
    if (k_text == nil)
      return std::unexpected(kClipboardStringCreationFailed);
    return k_text;
  }
  @catch (NSException* exception)
  {
    if ([exception.name isEqualToString:NSMallocException])
      throw std::bad_alloc();
    return std::unexpected(kClipboardStringCreationFailed);
  }
}

}  // namespace

std::expected<void, std::string_view> publishPasteboardString(
    id<NpPasteboardPublishing> a_pasteboard, NSString* a_text)
{
  @try
  {
    if (a_pasteboard == nil)
      return std::unexpected(kClipboardUnavailable);
    [a_pasteboard declareTypes:@[ NSPasteboardTypeString ] owner:nil];
    if (![a_pasteboard setString:a_text forType:NSPasteboardTypeString])
      return std::unexpected(kClipboardWriteFailed);
    return {};
  }
  @catch (NSException*)
  {
    return std::unexpected(kClipboardCommunicationFailed);
  }
}

std::expected<void, std::string_view> writeClipboardText(std::string_view a_text)
{
  @autoreleasepool
  {
    const auto k_text = makePasteboardString(a_text);
    if (!k_text)
      return std::unexpected(k_text.error());
    @try
    {
      return publishPasteboardString(NSPasteboard.generalPasteboard, *k_text);
    }
    @catch (NSException*)
    {
      return std::unexpected(kClipboardCommunicationFailed);
    }
  }
}

}  // namespace np
