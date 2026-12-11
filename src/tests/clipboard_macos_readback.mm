#import <AppKit/NSPasteboard.h>
#import <AppKit/NSPasteboardItem.h>
#import <Foundation/NSArray.h>
#import <Foundation/NSData.h>
#import <Foundation/NSException.h>
#import <Foundation/NSString.h>

#include <cstdio>

int main()
{
  @autoreleasepool
  {
    @try
    {
      NSArray<NSPasteboardItem*>* const k_items = NSPasteboard.generalPasteboard.pasteboardItems;
      if (k_items.count != 1)
        return 1;
      NSPasteboardItem* const k_item = k_items.firstObject;
      if (![k_item.types containsObject:NSPasteboardTypeString])
        return 2;
      NSString* const k_text = [k_item stringForType:NSPasteboardTypeString];
      NSData* const k_bytes = [k_text dataUsingEncoding:NSUTF8StringEncoding];
      if (k_bytes == nil)
        return 3;
      if (k_bytes.length != 0 &&
          std::fwrite(k_bytes.bytes, 1, k_bytes.length, stdout) != k_bytes.length)
        return 4;
      return std::fflush(stdout) == 0 ? 0 : 4;
    }
    @catch (NSException*)
    {
      return 5;
    }
  }
}
