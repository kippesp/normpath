#include "clipboard.h"
#include "clipboard_macos_private.h"

#import <AppKit/NSErrors.h>
#import <AppKit/NSPasteboard.h>
#import <Foundation/NSArray.h>
#import <Foundation/NSException.h>
#import <Foundation/NSObject.h>
#import <Foundation/NSString.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace {

enum class WriteResult : std::uint8_t {
  kSuccess,
  kRefused,
  kCommunicationException,
  kAllocationException,
};

struct Observation {
  NSArray<NSPasteboardType>* types = nil;
  NSString* text = nil;
  NSPasteboardType type = nil;
  unsigned declarations = 0;
  unsigned writes = 0;
  bool owner_was_nil = false;
  bool declared_before_write = false;
};

// Restore stderr even when a test assertion or native operation throws.
class StderrRedirect {
public:
  explicit StderrRedirect(std::FILE* a_target) : saved_(dup(STDERR_FILENO))
  {
    REQUIRE(saved_ >= 0);
    const bool k_redirected =
        std::fflush(stderr) == 0 && dup2(fileno(a_target), STDERR_FILENO) >= 0;
    if (!k_redirected)
      (void)close(saved_);
    REQUIRE(k_redirected);
  }

  StderrRedirect(const StderrRedirect&) = delete;
  StderrRedirect& operator=(const StderrRedirect&) = delete;
  StderrRedirect(StderrRedirect&&) = delete;
  StderrRedirect& operator=(StderrRedirect&&) = delete;

  ~StderrRedirect()
  {
    // NOLINTNEXTLINE(cert-err33-c): Always attempt to restore the descriptor.
    (void)std::fflush(stderr);
    (void)dup2(saved_, STDERR_FILENO);
    (void)close(saved_);
  }

private:
  int saved_;
};

}  // namespace

@interface NpTestPasteboard : NSObject <NpPasteboardPublishing>
@property(nonatomic, assign) Observation* observation;
@property(nonatomic, assign) WriteResult writeResult;
@end

@implementation NpTestPasteboard
@synthesize observation = observation_;
@synthesize writeResult = write_result_;

- (NSInteger)declareTypes:(NSArray<NSPasteboardType>*)a_types owner:(id)a_owner
{
  auto& observation = *self.observation;
  observation.types = a_types;
  observation.owner_was_nil = a_owner == nil;
  ++observation.declarations;
  return 1;
}

- (BOOL)setString:(NSString*)a_text forType:(NSPasteboardType)a_type
{
  auto& observation = *self.observation;
  observation.text = a_text;
  observation.type = a_type;
  observation.declared_before_write = observation.declarations != 0;
  ++observation.writes;
  switch (self.writeResult)
  {
    case WriteResult::kSuccess:
      return YES;
    case WriteResult::kRefused:
      return NO;
    case WriteResult::kCommunicationException:
      @throw [NSException exceptionWithName:NSPasteboardCommunicationException
                                     reason:@"test refusal"
                                   userInfo:nil];
    case WriteResult::kAllocationException:
      @throw [NSException exceptionWithName:NSMallocException
                                     reason:@"test allocation failure"
                                   userInfo:nil];
  }
}
@end

TEST_CASE("Mac pasteboard publication declares and writes one plain string")
{
  @autoreleasepool
  {
    Observation observation;
    NpTestPasteboard* const k_board = [[[NpTestPasteboard alloc] init] autorelease];
    k_board.observation = &observation;
    NSString* const k_text = @"'/tmp/é😀'\nsecond";
    const std::unique_ptr<std::FILE, decltype(&std::fclose)> k_stderr(std::tmpfile(), std::fclose);
    REQUIRE(k_stderr != nullptr);

    {
      const StderrRedirect k_capture(k_stderr.get());
      SECTION("write succeeds")
      {
        k_board.writeResult = WriteResult::kSuccess;
        CHECK(np::publishPasteboardString(k_board, k_text).has_value());
      }
      SECTION("write refuses")
      {
        k_board.writeResult = WriteResult::kRefused;
        const auto k_result = np::publishPasteboardString(k_board, k_text);
        REQUIRE_FALSE(k_result.has_value());
        CHECK(k_result.error() == np::kClipboardWriteFailed);
      }
      SECTION("pasteboard communication raises an exception")
      {
        k_board.writeResult = WriteResult::kCommunicationException;
        const auto k_result = np::publishPasteboardString(k_board, k_text);
        REQUIRE_FALSE(k_result.has_value());
        CHECK(k_result.error() == np::kClipboardCommunicationFailed);
      }
      SECTION("an exception from native publication remains a native failure")
      {
        k_board.writeResult = WriteResult::kAllocationException;
        const auto k_result = np::publishPasteboardString(k_board, k_text);
        REQUIRE_FALSE(k_result.has_value());
        CHECK(k_result.error() == np::kClipboardCommunicationFailed);
      }
    }

    REQUIRE(std::fseek(k_stderr.get(), 0, SEEK_SET) == 0);
    CHECK(std::fgetc(k_stderr.get()) == EOF);
    CHECK(std::ferror(k_stderr.get()) == 0);
    CHECK(observation.declarations == 1);
    CHECK(observation.writes == 1);
    CHECK(observation.owner_was_nil);
    CHECK(observation.declared_before_write);
    CHECK(observation.types.count == 1);
    CHECK([observation.types.firstObject isEqualToString:NSPasteboardTypeString]);
    CHECK([observation.type isEqualToString:NSPasteboardTypeString]);
    CHECK([observation.text isEqualToString:k_text]);
  }
}
