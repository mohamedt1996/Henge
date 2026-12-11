/* Hand-written Foundation functions, constants and enums (values as in Apple's public SDK). */
#pragma once
#import <objcgen/_prelude.h>
@class NSString, NSArray, NSError, NSDictionary;
NS_ASSUME_NONNULL_BEGIN

/* NSObjCRuntime */
typedef NS_ENUM(NSInteger, NSComparisonResult) { NSOrderedAscending = -1L, NSOrderedSame, NSOrderedDescending };
typedef NSComparisonResult (^NSComparator)(id obj1, id obj2);
typedef NS_OPTIONS(NSUInteger, NSEnumerationOptions) { NSEnumerationConcurrent = (1UL << 0), NSEnumerationReverse = (1UL << 1) };
typedef NS_OPTIONS(NSUInteger, NSSortOptions) { NSSortConcurrent = (1UL << 0), NSSortStable = (1UL << 4) };
typedef NS_ENUM(NSInteger, NSQualityOfService) { NSQualityOfServiceUserInteractive = 0x21, NSQualityOfServiceUserInitiated = 0x19,
    NSQualityOfServiceUtility = 0x11, NSQualityOfServiceBackground = 0x09, NSQualityOfServiceDefault = -1 };
FOUNDATION_EXPORT NSString *NSStringFromSelector(SEL aSelector);
FOUNDATION_EXPORT SEL NSSelectorFromString(NSString *aSelectorName);
FOUNDATION_EXPORT NSString *NSStringFromClass(Class aClass);
FOUNDATION_EXPORT Class _Nullable NSClassFromString(NSString *aClassName);
FOUNDATION_EXPORT NSString *NSStringFromProtocol(Protocol *proto);
FOUNDATION_EXPORT Protocol * _Nullable NSProtocolFromString(NSString *namestr);
FOUNDATION_EXPORT const char *NSGetSizeAndAlignment(const char *typePtr, NSUInteger * _Nullable sizep, NSUInteger * _Nullable alignp);
FOUNDATION_EXPORT void NSLog(NSString *format, ...) NS_FORMAT_FUNCTION(1, 2) NS_NO_TAIL_CALL;
FOUNDATION_EXPORT void NSLogv(NSString *format, va_list args) NS_FORMAT_FUNCTION(1, 0) NS_NO_TAIL_CALL;
FOUNDATION_EXPORT NSString *NSStringFromRange(NSRange range);
FOUNDATION_EXPORT NSRange NSRangeFromString(NSString *aString);
FOUNDATION_EXPORT NSRange NSUnionRange(NSRange range1, NSRange range2);
FOUNDATION_EXPORT NSRange NSIntersectionRange(NSRange range1, NSRange range2);
#define NSStringFromCGRect(r) NSStringFromRect(r)

/* NSString */
typedef NSUInteger NSStringEncoding;
enum {
    NSASCIIStringEncoding = 1, NSNEXTSTEPStringEncoding = 2, NSJapaneseEUCStringEncoding = 3, NSUTF8StringEncoding = 4,
    NSISOLatin1StringEncoding = 5, NSSymbolStringEncoding = 6, NSNonLossyASCIIStringEncoding = 7, NSShiftJISStringEncoding = 8,
    NSISOLatin2StringEncoding = 9, NSUnicodeStringEncoding = 10, NSWindowsCP1251StringEncoding = 11,
    NSWindowsCP1252StringEncoding = 12, NSWindowsCP1253StringEncoding = 13, NSWindowsCP1254StringEncoding = 14,
    NSWindowsCP1250StringEncoding = 15, NSISO2022JPStringEncoding = 21, NSMacOSRomanStringEncoding = 30,
    NSUTF16StringEncoding = NSUnicodeStringEncoding, NSUTF16BigEndianStringEncoding = 0x90000100,
    NSUTF16LittleEndianStringEncoding = 0x94000100, NSUTF32StringEncoding = 0x8c000100,
    NSUTF32BigEndianStringEncoding = 0x98000100, NSUTF32LittleEndianStringEncoding = 0x9c000100
};
typedef NS_OPTIONS(NSUInteger, NSStringCompareOptions) {
    NSCaseInsensitiveSearch = 1, NSLiteralSearch = 2, NSBackwardsSearch = 4, NSAnchoredSearch = 8, NSNumericSearch = 64,
    NSDiacriticInsensitiveSearch = 128, NSWidthInsensitiveSearch = 256, NSForcedOrderingSearch = 512,
    NSRegularExpressionSearch = 1024 };
typedef NS_OPTIONS(NSUInteger, NSStringEncodingConversionOptions) {
    NSStringEncodingConversionAllowLossy = 1, NSStringEncodingConversionExternalRepresentation = 2 };
typedef NS_OPTIONS(NSUInteger, NSStringEnumerationOptions) {
    NSStringEnumerationByLines = 0, NSStringEnumerationByParagraphs = 1, NSStringEnumerationByComposedCharacterSequences = 2,
    NSStringEnumerationByWords = 3, NSStringEnumerationBySentences = 4, NSStringEnumerationByCaretPositions = 5,
    NSStringEnumerationByDeletionClusters = 6, NSStringEnumerationReverse = 1UL << 8,
    NSStringEnumerationSubstringNotRequired = 1UL << 9, NSStringEnumerationLocalized = 1UL << 10 };
typedef NSString *NSStringTransform;
typedef NSString *NSStringEncodingDetectionOptionsKey;
typedef unsigned short unichar;
FOUNDATION_EXPORT NSString * const NSCharacterConversionException;
FOUNDATION_EXPORT NSString * const NSParseErrorException;

/* Errors and exceptions */
typedef NSString *NSErrorDomain;
typedef NSString *NSErrorUserInfoKey;
typedef NSString *NSExceptionName;
FOUNDATION_EXPORT NSErrorDomain const NSCocoaErrorDomain;
FOUNDATION_EXPORT NSErrorDomain const NSPOSIXErrorDomain;
FOUNDATION_EXPORT NSErrorDomain const NSOSStatusErrorDomain;
FOUNDATION_EXPORT NSErrorDomain const NSMachErrorDomain;
FOUNDATION_EXPORT NSErrorDomain const NSURLErrorDomain;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSUnderlyingErrorKey;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSLocalizedDescriptionKey;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSLocalizedFailureReasonErrorKey;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSLocalizedRecoverySuggestionErrorKey;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSFilePathErrorKey;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSURLErrorKey;
FOUNDATION_EXPORT NSErrorUserInfoKey const NSStringEncodingErrorKey;
FOUNDATION_EXPORT NSExceptionName const NSGenericException;
FOUNDATION_EXPORT NSExceptionName const NSRangeException;
FOUNDATION_EXPORT NSExceptionName const NSInvalidArgumentException;
FOUNDATION_EXPORT NSExceptionName const NSInternalInconsistencyException;
FOUNDATION_EXPORT NSExceptionName const NSMallocException;
FOUNDATION_EXPORT NSExceptionName const NSObjectInaccessibleException;
FOUNDATION_EXPORT NSExceptionName const NSDestinationInvalidException;
FOUNDATION_EXPORT NSExceptionName const NSPortTimeoutException;
FOUNDATION_EXPORT NSExceptionName const NSInvalidReceivePortException;
FOUNDATION_EXPORT NSExceptionName const NSInvalidSendPortException;
FOUNDATION_EXPORT NSExceptionName const NSPortReceiveException;
FOUNDATION_EXPORT NSExceptionName const NSPortSendException;
FOUNDATION_EXPORT NSExceptionName const NSFileHandleOperationException;
typedef void NSUncaughtExceptionHandler(NSException *exception);
FOUNDATION_EXPORT NSUncaughtExceptionHandler * _Nullable NSGetUncaughtExceptionHandler(void);
FOUNDATION_EXPORT void NSSetUncaughtExceptionHandler(NSUncaughtExceptionHandler * _Nullable);
enum { NSFileNoSuchFileError = 4, NSFileLockingError = 255, NSFileReadUnknownError = 256, NSFileReadNoPermissionError = 257,
    NSFileReadInvalidFileNameError = 258, NSFileReadCorruptFileError = 259, NSFileReadNoSuchFileError = 260,
    NSFileWriteUnknownError = 512, NSFileWriteNoPermissionError = 513, NSFileWriteFileExistsError = 516,
    NSFileWriteOutOfSpaceError = 640, NSPropertyListReadCorruptError = 3840, NSFeatureUnsupportedError = 3328,
    NSUserCancelledError = 3072, NSValidationErrorMinimum = 1024 };

#define NSAssert(condition, desc, ...) do { if (__builtin_expect(!(condition), 0)) { \
    [[NSAssertionHandler currentHandler] handleFailureInMethod:_cmd object:self \
        file:[NSString stringWithUTF8String:__FILE__] lineNumber:__LINE__ description:(desc), ##__VA_ARGS__]; } } while (0)
#define NSCAssert(condition, desc, ...) do { if (__builtin_expect(!(condition), 0)) { \
    [[NSAssertionHandler currentHandler] handleFailureInFunction:[NSString stringWithUTF8String:__func__] \
        file:[NSString stringWithUTF8String:__FILE__] lineNumber:__LINE__ description:(desc), ##__VA_ARGS__]; } } while (0)
#define NSParameterAssert(condition) NSAssert((condition), @"Invalid parameter not satisfying: %@", @#condition)
#define NSCParameterAssert(condition) NSCAssert((condition), @"Invalid parameter not satisfying: %@", @#condition)

/* JSON, property lists, data */
typedef NS_OPTIONS(NSUInteger, NSJSONReadingOptions) {
    NSJSONReadingMutableContainers = (1UL << 0), NSJSONReadingMutableLeaves = (1UL << 1),
    NSJSONReadingFragmentsAllowed = (1UL << 2), NSJSONReadingJSON5Allowed = (1UL << 3), NSJSONReadingTopLevelDictionaryAssumed = (1UL << 4),
    NSJSONReadingAllowFragments = NSJSONReadingFragmentsAllowed };
typedef NS_OPTIONS(NSUInteger, NSJSONWritingOptions) {
    NSJSONWritingPrettyPrinted = (1UL << 0), NSJSONWritingSortedKeys = (1UL << 1),
    NSJSONWritingFragmentsAllowed = (1UL << 2), NSJSONWritingWithoutEscapingSlashes = (1UL << 3) };
typedef NS_OPTIONS(NSUInteger, NSPropertyListMutabilityOptions) {
    NSPropertyListImmutable = 0, NSPropertyListMutableContainers = 1, NSPropertyListMutableContainersAndLeaves = 2 };
typedef NS_ENUM(NSUInteger, NSPropertyListFormat) {
    NSPropertyListOpenStepFormat = 1, NSPropertyListXMLFormat_v1_0 = 100, NSPropertyListBinaryFormat_v1_0 = 200 };
typedef NSPropertyListMutabilityOptions NSPropertyListReadOptions;
typedef NSUInteger NSPropertyListWriteOptions;
typedef NS_OPTIONS(NSUInteger, NSDataReadingOptions) {
    NSDataReadingMappedIfSafe = 1UL << 0, NSDataReadingUncached = 1UL << 1, NSDataReadingMappedAlways = 1UL << 3 };
typedef NS_OPTIONS(NSUInteger, NSDataWritingOptions) {
    NSDataWritingAtomic = 1UL << 0, NSDataWritingWithoutOverwriting = 1UL << 1,
    NSDataWritingFileProtectionNone = 0x10000000, NSDataWritingFileProtectionComplete = 0x20000000,
    NSDataWritingFileProtectionCompleteUnlessOpen = 0x30000000,
    NSDataWritingFileProtectionCompleteUntilFirstUserAuthentication = 0x40000000, NSDataWritingFileProtectionMask = 0xf0000000 };
typedef NS_OPTIONS(NSUInteger, NSDataBase64EncodingOptions) {
    NSDataBase64Encoding64CharacterLineLength = 1UL << 0, NSDataBase64Encoding76CharacterLineLength = 1UL << 1,
    NSDataBase64EncodingEndLineWithCarriageReturn = 1UL << 4, NSDataBase64EncodingEndLineWithLineFeed = 1UL << 5 };
typedef NS_OPTIONS(NSUInteger, NSDataBase64DecodingOptions) { NSDataBase64DecodingIgnoreUnknownCharacters = 1UL << 0 };
typedef NS_OPTIONS(NSUInteger, NSDataSearchOptions) { NSDataSearchBackwards = 1UL << 0, NSDataSearchAnchored = 1UL << 1 };
typedef NS_ENUM(NSInteger, NSDataCompressionAlgorithm) {
    NSDataCompressionAlgorithmLZFSE = 0, NSDataCompressionAlgorithmLZ4, NSDataCompressionAlgorithmLZMA, NSDataCompressionAlgorithmZlib };

/* Files */
typedef NSString *NSFileAttributeKey;
typedef NSString *NSFileAttributeType;
typedef NSString *NSFileProtectionType;
typedef NSString *NSURLResourceKey;
typedef NSString *NSRunLoopMode;
typedef NSString *NSNotificationName;
typedef NSString *NSKeyValueChangeKey;
typedef NSString *NSProgressKind;
typedef NSString *NSProgressUserInfoKey;
typedef NSString *NSURLFileResourceType;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileType;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeDirectory;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeRegular;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeSymbolicLink;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeSocket;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeCharacterSpecial;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeBlockSpecial;
FOUNDATION_EXPORT NSFileAttributeType const NSFileTypeUnknown;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileSize;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileModificationDate;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileCreationDate;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileReferenceCount;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileDeviceIdentifier;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileOwnerAccountName;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileGroupOwnerAccountName;
FOUNDATION_EXPORT NSFileAttributeKey const NSFilePosixPermissions;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileSystemNumber;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileSystemFileNumber;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileOwnerAccountID;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileGroupOwnerAccountID;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileImmutable;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileProtectionKey;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileSystemSize;
FOUNDATION_EXPORT NSFileAttributeKey const NSFileSystemFreeSize;
FOUNDATION_EXPORT NSFileProtectionType const NSFileProtectionNone;
FOUNDATION_EXPORT NSFileProtectionType const NSFileProtectionComplete;
FOUNDATION_EXPORT NSFileProtectionType const NSFileProtectionCompleteUntilFirstUserAuthentication;
FOUNDATION_EXPORT NSURLResourceKey const NSURLIsDirectoryKey;
FOUNDATION_EXPORT NSURLResourceKey const NSURLIsRegularFileKey;
FOUNDATION_EXPORT NSURLResourceKey const NSURLIsSymbolicLinkKey;
FOUNDATION_EXPORT NSURLResourceKey const NSURLFileSizeKey;
FOUNDATION_EXPORT NSURLResourceKey const NSURLNameKey;
FOUNDATION_EXPORT NSURLResourceKey const NSURLContentModificationDateKey;
FOUNDATION_EXPORT NSURLResourceKey const NSURLIsExcludedFromBackupKey;
typedef NS_OPTIONS(NSUInteger, NSDirectoryEnumerationOptions) {
    NSDirectoryEnumerationSkipsSubdirectoryDescendants = 1UL << 0, NSDirectoryEnumerationSkipsPackageDescendants = 1UL << 1,
    NSDirectoryEnumerationSkipsHiddenFiles = 1UL << 2, NSDirectoryEnumerationIncludesDirectoriesPostOrder = 1UL << 3,
    NSDirectoryEnumerationProducesRelativePathURLs = 1UL << 4 };
typedef NS_OPTIONS(NSUInteger, NSFileManagerItemReplacementOptions) {
    NSFileManagerItemReplacementUsingNewMetadataOnly = 1UL << 0, NSFileManagerItemReplacementWithoutDeletingBackupItem = 1UL << 1 };
typedef NS_OPTIONS(NSUInteger, NSVolumeEnumerationOptions) {
    NSVolumeEnumerationSkipHiddenVolumes = 1UL << 1, NSVolumeEnumerationProduceFileReferenceURLs = 1UL << 2 };
typedef NS_ENUM(NSUInteger, NSSearchPathDirectory) {
    NSApplicationDirectory = 1, NSDemoApplicationDirectory, NSDeveloperApplicationDirectory, NSAdminApplicationDirectory,
    NSLibraryDirectory, NSDeveloperDirectory, NSUserDirectory, NSDocumentationDirectory, NSDocumentDirectory,
    NSCoreServiceDirectory, NSAutosavedInformationDirectory = 11, NSDesktopDirectory = 12, NSCachesDirectory = 13,
    NSApplicationSupportDirectory = 14, NSDownloadsDirectory = 15, NSInputMethodsDirectory = 16, NSMoviesDirectory = 17,
    NSMusicDirectory = 18, NSPicturesDirectory = 19, NSPrinterDescriptionDirectory = 20, NSSharedPublicDirectory = 21,
    NSPreferencePanesDirectory = 22, NSItemReplacementDirectory = 99, NSAllApplicationsDirectory = 100,
    NSAllLibrariesDirectory = 101, NSTrashDirectory = 102 };
typedef NS_OPTIONS(NSUInteger, NSSearchPathDomainMask) {
    NSUserDomainMask = 1, NSLocalDomainMask = 2, NSNetworkDomainMask = 4, NSSystemDomainMask = 8, NSAllDomainsMask = 0x0ffff };
FOUNDATION_EXPORT NSArray<NSString *> *NSSearchPathForDirectoriesInDomains(NSSearchPathDirectory directory, NSSearchPathDomainMask domainMask, BOOL expandTilde);
FOUNDATION_EXPORT NSString *NSUserName(void);
FOUNDATION_EXPORT NSString *NSFullUserName(void);
FOUNDATION_EXPORT NSString *NSHomeDirectory(void);
FOUNDATION_EXPORT NSString * _Nullable NSHomeDirectoryForUser(NSString * _Nullable userName);
FOUNDATION_EXPORT NSString *NSTemporaryDirectory(void);
FOUNDATION_EXPORT NSString *NSOpenStepRootDirectory(void);
typedef NS_ENUM(NSInteger, NSURLBookmarkCreationOptions) { NSURLBookmarkCreationMinimalBookmark = 1 << 9 };
typedef NS_OPTIONS(NSUInteger, NSFileWrapperReadingOptions) { NSFileWrapperReadingImmediate = 1 << 0, NSFileWrapperReadingWithoutMapping = 1 << 1 };

/* Run loops, notifications, threads, processes */
FOUNDATION_EXPORT NSRunLoopMode const NSDefaultRunLoopMode;
FOUNDATION_EXPORT NSRunLoopMode const NSRunLoopCommonModes;
FOUNDATION_EXPORT NSNotificationName const NSFileHandleReadCompletionNotification;
FOUNDATION_EXPORT NSNotificationName const NSFileHandleReadToEndOfFileCompletionNotification;
FOUNDATION_EXPORT NSNotificationName const NSFileHandleDataAvailableNotification;
FOUNDATION_EXPORT NSNotificationName const NSTaskDidTerminateNotification;
FOUNDATION_EXPORT NSNotificationName const NSThreadWillExitNotification;
FOUNDATION_EXPORT NSNotificationName const NSProcessInfoThermalStateDidChangeNotification;
FOUNDATION_EXPORT NSString * const NSFileHandleNotificationDataItem;
FOUNDATION_EXPORT NSString * const NSFileHandleNotificationFileHandleItem;
typedef NS_ENUM(NSInteger, NSTaskTerminationReason) { NSTaskTerminationReasonExit = 1, NSTaskTerminationReasonUncaughtSignal = 2 };
typedef NS_ENUM(NSInteger, NSProcessInfoThermalState) {
    NSProcessInfoThermalStateNominal, NSProcessInfoThermalStateFair, NSProcessInfoThermalStateSerious, NSProcessInfoThermalStateCritical };
typedef NS_OPTIONS(uint64_t, NSActivityOptions) {
    NSActivityIdleDisplaySleepDisabled = (1ULL << 40), NSActivityIdleSystemSleepDisabled = (1ULL << 20),
    NSActivitySuddenTerminationDisabled = (1ULL << 14), NSActivityAutomaticTerminationDisabled = (1ULL << 15),
    NSActivityAnimationTrackingEnabled = (1ULL << 45), NSActivityTrackingEnabled = (1ULL << 46),
    NSActivityUserInitiated = (0x00FFFFFFULL | NSActivityIdleSystemSleepDisabled),
    NSActivityUserInitiatedAllowingIdleSystemSleep = (NSActivityUserInitiated & ~NSActivityIdleSystemSleepDisabled),
    NSActivityBackground = 0x000000FFULL, NSActivityLatencyCritical = 0xFF00000000ULL,
    NSActivityUserInteractive = (NSActivityUserInitiated | NSActivityLatencyCritical) };
typedef NS_ENUM(NSInteger, NSOperationQueuePriority) {
    NSOperationQueuePriorityVeryLow = -8L, NSOperationQueuePriorityLow = -4L, NSOperationQueuePriorityNormal = 0,
    NSOperationQueuePriorityHigh = 4, NSOperationQueuePriorityVeryHigh = 8 };
#define NSOperationQueueDefaultMaxConcurrentOperationCount (-1)
typedef NS_OPTIONS(NSUInteger, NSKeyValueObservingOptions) {
    NSKeyValueObservingOptionNew = 0x01, NSKeyValueObservingOptionOld = 0x02, NSKeyValueObservingOptionInitial = 0x04,
    NSKeyValueObservingOptionPrior = 0x08 };
FOUNDATION_EXPORT NSKeyValueChangeKey const NSKeyValueChangeKindKey;
FOUNDATION_EXPORT NSKeyValueChangeKey const NSKeyValueChangeNewKey;
FOUNDATION_EXPORT NSKeyValueChangeKey const NSKeyValueChangeOldKey;
typedef NS_ENUM(NSUInteger, NSNotificationSuspensionBehavior) {
    NSNotificationSuspensionBehaviorDrop = 1, NSNotificationSuspensionBehaviorCoalesce = 2,
    NSNotificationSuspensionBehaviorHold = 3, NSNotificationSuspensionBehaviorDeliverImmediately = 4 };

/* Dates, formatters, numbers */
FOUNDATION_EXPORT NSString * const NSLocaleIdentifier;
typedef NS_ENUM(NSUInteger, NSDateFormatterStyle) {
    NSDateFormatterNoStyle = 0, NSDateFormatterShortStyle, NSDateFormatterMediumStyle, NSDateFormatterLongStyle, NSDateFormatterFullStyle };
typedef NS_ENUM(NSUInteger, NSNumberFormatterStyle) {
    NSNumberFormatterNoStyle = 0, NSNumberFormatterDecimalStyle = 1, NSNumberFormatterCurrencyStyle = 2,
    NSNumberFormatterPercentStyle = 3, NSNumberFormatterScientificStyle = 4, NSNumberFormatterSpellOutStyle = 5 };
typedef NS_OPTIONS(NSUInteger, NSCalendarUnit) {
    NSCalendarUnitEra = 2, NSCalendarUnitYear = 4, NSCalendarUnitMonth = 8, NSCalendarUnitDay = 16, NSCalendarUnitHour = 32,
    NSCalendarUnitMinute = 64, NSCalendarUnitSecond = 128, NSCalendarUnitWeekday = 512, NSCalendarUnitWeekdayOrdinal = 1024,
    NSCalendarUnitQuarter = 2048, NSCalendarUnitWeekOfMonth = 4096, NSCalendarUnitWeekOfYear = 8192,
    NSCalendarUnitYearForWeekOfYear = 16384, NSCalendarUnitNanosecond = 32768, NSCalendarUnitCalendar = 1048576,
    NSCalendarUnitTimeZone = 2097152 };
typedef NSString *NSCalendarIdentifier;
FOUNDATION_EXPORT NSCalendarIdentifier const NSCalendarIdentifierGregorian;
FOUNDATION_EXPORT NSCalendarIdentifier const NSCalendarIdentifierISO8601;
typedef NS_OPTIONS(NSUInteger, NSISO8601DateFormatOptions) {
    NSISO8601DateFormatWithYear = 1UL << 0, NSISO8601DateFormatWithMonth = 1UL << 1, NSISO8601DateFormatWithWeekOfYear = 1UL << 2,
    NSISO8601DateFormatWithDay = 1UL << 4, NSISO8601DateFormatWithTime = 1UL << 5, NSISO8601DateFormatWithTimeZone = 1UL << 6,
    NSISO8601DateFormatWithSpaceBetweenDateAndTime = 1UL << 7, NSISO8601DateFormatWithDashSeparatorInDate = 1UL << 8,
    NSISO8601DateFormatWithColonSeparatorInTime = 1UL << 9, NSISO8601DateFormatWithColonSeparatorInTimeZone = 1UL << 10,
    NSISO8601DateFormatWithFractionalSeconds = 1UL << 11, NSISO8601DateFormatWithFullDate = 275,
    NSISO8601DateFormatWithFullTime = 1632, NSISO8601DateFormatWithInternetDateTime = 1907 };
typedef NS_ENUM(NSUInteger, NSRoundingMode) { NSRoundPlain, NSRoundDown, NSRoundUp, NSRoundBankers };

/* Regular expressions, scanning, attributed strings */
typedef NS_OPTIONS(NSUInteger, NSRegularExpressionOptions) {
    NSRegularExpressionCaseInsensitive = 1 << 0, NSRegularExpressionAllowCommentsAndWhitespace = 1 << 1,
    NSRegularExpressionIgnoreMetacharacters = 1 << 2, NSRegularExpressionDotMatchesLineSeparators = 1 << 3,
    NSRegularExpressionAnchorsMatchLines = 1 << 4, NSRegularExpressionUseUnixLineSeparators = 1 << 5,
    NSRegularExpressionUseUnicodeWordBoundaries = 1 << 6 };
typedef NS_OPTIONS(NSUInteger, NSMatchingOptions) {
    NSMatchingReportProgress = 1 << 0, NSMatchingReportCompletion = 1 << 1, NSMatchingAnchored = 1 << 2,
    NSMatchingWithTransparentBounds = 1 << 3, NSMatchingWithoutAnchoringBounds = 1 << 4 };
typedef NS_OPTIONS(NSUInteger, NSMatchingFlags) {
    NSMatchingProgress = 1 << 0, NSMatchingCompleted = 1 << 1, NSMatchingHitEnd = 1 << 2, NSMatchingRequiredEnd = 1 << 3,
    NSMatchingInternalError = 1 << 4 };
typedef NSString *NSAttributedStringKey;
typedef NS_OPTIONS(NSUInteger, NSAttributedStringEnumerationOptions) {
    NSAttributedStringEnumerationReverse = (1UL << 1), NSAttributedStringEnumerationLongestEffectiveRangeNotRequired = (1UL << 20) };

/* Coding, URLs, networking */
typedef NS_ENUM(NSInteger, NSURLRequestCachePolicy) {
    NSURLRequestUseProtocolCachePolicy = 0, NSURLRequestReloadIgnoringLocalCacheData = 1,
    NSURLRequestReloadIgnoringLocalAndRemoteCacheData = 4, NSURLRequestReloadIgnoringCacheData = 1,
    NSURLRequestReturnCacheDataElseLoad = 2, NSURLRequestReturnCacheDataDontLoad = 3, NSURLRequestReloadRevalidatingCacheData = 5 };
typedef NS_ENUM(NSInteger, NSURLSessionResponseDisposition) {
    NSURLSessionResponseCancel = 0, NSURLSessionResponseAllow = 1, NSURLSessionResponseBecomeDownload = 2,
    NSURLSessionResponseBecomeStream = 3 };
typedef NS_ENUM(NSInteger, NSURLSessionAuthChallengeDisposition) {
    NSURLSessionAuthChallengeUseCredential = 0, NSURLSessionAuthChallengePerformDefaultHandling = 1,
    NSURLSessionAuthChallengeCancelAuthenticationChallenge = 2, NSURLSessionAuthChallengeRejectProtectionSpace = 3 };
typedef NS_ENUM(NSInteger, NSURLSessionTaskState) {
    NSURLSessionTaskStateRunning = 0, NSURLSessionTaskStateSuspended = 1, NSURLSessionTaskStateCanceling = 2, NSURLSessionTaskStateCompleted = 3 };
typedef NS_ENUM(NSUInteger, NSURLCredentialPersistence) {
    NSURLCredentialPersistenceNone, NSURLCredentialPersistenceForSession, NSURLCredentialPersistencePermanent, NSURLCredentialPersistenceSynchronizable };
FOUNDATION_EXPORT NSString * const NSURLAuthenticationMethodServerTrust;
FOUNDATION_EXPORT NSString * const NSURLAuthenticationMethodDefault;
FOUNDATION_EXPORT NSString * const NSURLAuthenticationMethodClientCertificate;
FOUNDATION_EXPORT const int64_t NSURLSessionTransferSizeUnknown;
typedef NS_ENUM(NSInteger, NSURLErrorCode) { NSURLErrorUnknown = -1, NSURLErrorCancelled = -999, NSURLErrorBadURL = -1000,
    NSURLErrorTimedOut = -1001, NSURLErrorUnsupportedURL = -1002, NSURLErrorCannotFindHost = -1003,
    NSURLErrorCannotConnectToHost = -1004, NSURLErrorNetworkConnectionLost = -1005, NSURLErrorNotConnectedToInternet = -1009,
    NSURLErrorBadServerResponse = -1011, NSURLErrorSecureConnectionFailed = -1200 };
typedef NS_ENUM(NSInteger, NSDecodingFailurePolicy) { NSDecodingFailurePolicyRaiseException, NSDecodingFailurePolicySetErrorAndReturn };
typedef NS_ENUM(NSUInteger, NSStreamStatus) {
    NSStreamStatusNotOpen = 0, NSStreamStatusOpening = 1, NSStreamStatusOpen = 2, NSStreamStatusReading = 3,
    NSStreamStatusWriting = 4, NSStreamStatusAtEnd = 5, NSStreamStatusClosed = 6, NSStreamStatusError = 7 };
typedef NS_OPTIONS(NSUInteger, NSStreamEvent) {
    NSStreamEventNone = 0, NSStreamEventOpenCompleted = 1UL << 0, NSStreamEventHasBytesAvailable = 1UL << 1,
    NSStreamEventHasSpaceAvailable = 1UL << 2, NSStreamEventErrorOccurred = 1UL << 3, NSStreamEventEndEncountered = 1UL << 4 };
typedef NS_ENUM(NSUInteger, NSPredicateOperatorType) { NSLessThanPredicateOperatorType = 0, NSEqualToPredicateOperatorType = 4 };
typedef NS_OPTIONS(NSUInteger, NSBinarySearchingOptions) {
    NSBinarySearchingFirstEqual = (1UL << 8), NSBinarySearchingLastEqual = (1UL << 9), NSBinarySearchingInsertionIndex = (1UL << 10) };
typedef NS_OPTIONS(NSUInteger, NSPointerFunctionsOptions) {
    NSPointerFunctionsStrongMemory = (0UL << 0), NSPointerFunctionsOpaqueMemory = (2UL << 0),
    NSPointerFunctionsMallocMemory = (3UL << 0), NSPointerFunctionsMachVirtualMemory = (4UL << 0),
    NSPointerFunctionsWeakMemory = (5UL << 0), NSPointerFunctionsObjectPersonality = (0UL << 8),
    NSPointerFunctionsOpaquePersonality = (1UL << 8), NSPointerFunctionsObjectPointerPersonality = (2UL << 8),
    NSPointerFunctionsCStringPersonality = (3UL << 8), NSPointerFunctionsStructPersonality = (4UL << 8),
    NSPointerFunctionsIntegerPersonality = (5UL << 8), NSPointerFunctionsCopyIn = (1UL << 16) };
typedef NSPointerFunctionsOptions NSHashTableOptions;
typedef NSPointerFunctionsOptions NSMapTableOptions;
enum { NSHashTableStrongMemory = 0, NSHashTableCopyIn = NSPointerFunctionsCopyIn,
    NSHashTableObjectPointerPersonality = NSPointerFunctionsObjectPointerPersonality, NSHashTableWeakMemory = NSPointerFunctionsWeakMemory };
enum { NSMapTableStrongMemory = 0, NSMapTableCopyIn = NSPointerFunctionsCopyIn,
    NSMapTableObjectPointerPersonality = NSPointerFunctionsObjectPointerPersonality, NSMapTableWeakMemory = NSPointerFunctionsWeakMemory };
typedef NS_ENUM(NSUInteger, NSKeyValueChange) {
    NSKeyValueChangeSetting = 1, NSKeyValueChangeInsertion = 2, NSKeyValueChangeRemoval = 3, NSKeyValueChangeReplacement = 4 };

/* Byte order, geometry helpers */
NS_INLINE uint16_t NSSwapShort(uint16_t v) { return __builtin_bswap16(v); }
NS_INLINE uint32_t NSSwapInt(uint32_t v) { return __builtin_bswap32(v); }
NS_INLINE uint64_t NSSwapLongLong(uint64_t v) { return __builtin_bswap64(v); }
NS_INLINE uint32_t NSSwapHostIntToBig(uint32_t v) { return __builtin_bswap32(v); }
NS_INLINE uint32_t NSSwapBigIntToHost(uint32_t v) { return __builtin_bswap32(v); }
NS_INLINE uint16_t NSSwapHostShortToBig(uint16_t v) { return __builtin_bswap16(v); }
NS_INLINE uint16_t NSSwapBigShortToHost(uint16_t v) { return __builtin_bswap16(v); }
NS_INLINE uint64_t NSSwapHostLongLongToBig(uint64_t v) { return __builtin_bswap64(v); }
NS_INLINE uint64_t NSSwapBigLongLongToHost(uint64_t v) { return __builtin_bswap64(v); }
NS_INLINE uint32_t NSSwapHostIntToLittle(uint32_t v) { return v; }
NS_INLINE uint32_t NSSwapLittleIntToHost(uint32_t v) { return v; }

FOUNDATION_EXPORT double NSFoundationVersionNumber;
FOUNDATION_EXPORT void *NSAllocateMemoryPages(NSUInteger bytes);
FOUNDATION_EXPORT void NSDeallocateMemoryPages(void *ptr, NSUInteger bytes);
FOUNDATION_EXPORT NSUInteger NSPageSize(void);
FOUNDATION_EXPORT NSUInteger NSRealMemoryAvailable(void);
FOUNDATION_EXPORT id NSAllocateObject(Class aClass, NSUInteger extraBytes, NSZone * _Nullable zone) NS_AUTOMATED_REFCOUNT_UNAVAILABLE;

NS_INLINE id _Nullable CFBridgingRelease(CFTypeRef _Nullable X) { return (__bridge_transfer id)X; }
NS_INLINE CFTypeRef _Nullable CFBridgingRetain(id _Nullable X) { return (__bridge_retained CFTypeRef)X; }

/* NSURL resource keys and values, file protection (exported names harvested from the stub dylibs) */
typedef NSString *NSURLFileProtectionType;
typedef NSString *NSURLUbiquitousItemDownloadingStatus;
typedef NSString *NSURLThumbnailDictionaryItem;
FOUNDATION_EXPORT NSString *const NSFileProtectionCompleteUnlessOpen;
FOUNDATION_EXPORT NSString *const NSFileProtectionCompleteUntilUserAuthentication;
FOUNDATION_EXPORT NSString *const NSFileProtectionCompleteWhenUserInactive;
FOUNDATION_EXPORT NSString *const NSFileProtectionWriteOnly;
FOUNDATION_EXPORT NSString *const NSURLAddedToDirectoryDateKey;
FOUNDATION_EXPORT NSString *const NSURLAttributeModificationDateKey;
FOUNDATION_EXPORT NSString *const NSURLCanonicalPathKey;
FOUNDATION_EXPORT NSString *const NSURLContentAccessDateKey;
FOUNDATION_EXPORT NSString *const NSURLContentTypeKey;
FOUNDATION_EXPORT NSString *const NSURLCreationDateKey;
FOUNDATION_EXPORT NSString *const NSURLCustomIconKey;
FOUNDATION_EXPORT NSString *const NSURLDirectoryEntryCountKey;
FOUNDATION_EXPORT NSString *const NSURLDocumentIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLEffectiveIconKey;
FOUNDATION_EXPORT NSString *const NSURLErrorBackgroundTaskCancelledReasonKey;
FOUNDATION_EXPORT NSString *const NSURLErrorFailingURLErrorKey;
FOUNDATION_EXPORT NSString *const NSURLErrorFailingURLPeerTrustErrorKey;
FOUNDATION_EXPORT NSString *const NSURLErrorFailingURLStringErrorKey;
FOUNDATION_EXPORT NSString *const NSURLErrorNetworkUnavailableReasonKey;
FOUNDATION_EXPORT NSString *const NSURLFileAllocatedSizeKey;
FOUNDATION_EXPORT NSString *const NSURLFileContentIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLFileIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLFileProtectionComplete;
FOUNDATION_EXPORT NSString *const NSURLFileProtectionCompleteUnlessOpen;
FOUNDATION_EXPORT NSString *const NSURLFileProtectionCompleteUntilFirstUserAuthentication;
FOUNDATION_EXPORT NSString *const NSURLFileProtectionCompleteWhenUserInactive;
FOUNDATION_EXPORT NSString *const NSURLFileProtectionKey;
FOUNDATION_EXPORT NSString *const NSURLFileProtectionNone;
FOUNDATION_EXPORT NSString *const NSURLFileResourceIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeBlockSpecial;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeCharacterSpecial;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeDirectory;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeKey;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeNamedPipe;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeRegular;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeSocket;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeSymbolicLink;
FOUNDATION_EXPORT NSString *const NSURLFileResourceTypeUnknown;
FOUNDATION_EXPORT NSString *const NSURLFileSecurityKey;
FOUNDATION_EXPORT NSString *const NSURLGenerationIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLHasHiddenExtensionKey;
FOUNDATION_EXPORT NSString *const NSURLIsAliasFileKey;
FOUNDATION_EXPORT NSString *const NSURLIsApplicationKey;
FOUNDATION_EXPORT NSString *const NSURLIsExecutableKey;
FOUNDATION_EXPORT NSString *const NSURLIsHiddenKey;
FOUNDATION_EXPORT NSString *const NSURLIsMountTriggerKey;
FOUNDATION_EXPORT NSString *const NSURLIsPackageKey;
FOUNDATION_EXPORT NSString *const NSURLIsPurgeableKey;
FOUNDATION_EXPORT NSString *const NSURLIsReadableKey;
FOUNDATION_EXPORT NSString *const NSURLIsSparseKey;
FOUNDATION_EXPORT NSString *const NSURLIsSystemImmutableKey;
FOUNDATION_EXPORT NSString *const NSURLIsUbiquitousItemKey;
FOUNDATION_EXPORT NSString *const NSURLIsUserImmutableKey;
FOUNDATION_EXPORT NSString *const NSURLIsVolumeKey;
FOUNDATION_EXPORT NSString *const NSURLIsWritableKey;
FOUNDATION_EXPORT NSString *const NSURLKeysOfUnsetValuesKey;
FOUNDATION_EXPORT NSString *const NSURLLabelColorKey;
FOUNDATION_EXPORT NSString *const NSURLLabelNumberKey;
FOUNDATION_EXPORT NSString *const NSURLLinkCountKey;
FOUNDATION_EXPORT NSString *const NSURLLocalizedLabelKey;
FOUNDATION_EXPORT NSString *const NSURLLocalizedNameKey;
FOUNDATION_EXPORT NSString *const NSURLLocalizedTypeDescriptionKey;
FOUNDATION_EXPORT NSString *const NSURLMayHaveExtendedAttributesKey;
FOUNDATION_EXPORT NSString *const NSURLMayShareFileContentKey;
FOUNDATION_EXPORT NSString *const NSURLParentDirectoryURLKey;
FOUNDATION_EXPORT NSString *const NSURLPathKey;
FOUNDATION_EXPORT NSString *const NSURLPreferredIOBlockSizeKey;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceFTP;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceFTPProxy;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceHTTP;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceHTTPProxy;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceHTTPS;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceHTTPSProxy;
FOUNDATION_EXPORT NSString *const NSURLProtectionSpaceSOCKSProxy;
FOUNDATION_EXPORT NSString *const NSURLThumbnailDictionaryKey;
FOUNDATION_EXPORT NSString *const NSURLThumbnailKey;
FOUNDATION_EXPORT NSString *const NSURLTotalFileAllocatedSizeKey;
FOUNDATION_EXPORT NSString *const NSURLTotalFileSizeKey;
FOUNDATION_EXPORT NSString *const NSURLTypeIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemContainerDisplayNameKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemDownloadRequestedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemDownloadingErrorKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemDownloadingStatusKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemHasUnresolvedConflictsKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsDownloadedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsDownloadingKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsExcludedFromSyncKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsSharedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsSyncPausedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsUploadedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemIsUploadingKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemPercentDownloadedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemPercentUploadedKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemSupportedSyncControlsKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousItemUploadingErrorKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemCurrentUserPermissionsKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemCurrentUserRoleKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemMostRecentEditorNameComponentsKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemOwnerNameComponentsKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemOwnerNameKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemPermissionsKey;
FOUNDATION_EXPORT NSString *const NSURLUbiquitousSharedItemRoleKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeAvailableCapacityForImportantUsageKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeAvailableCapacityForOpportunisticUsageKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeAvailableCapacityKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeCreationDateKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIdentifierKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsAutomountedKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsBrowsableKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsEjectableKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsEncryptedKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsInternalKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsJournalingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsLocalKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsReadOnlyKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsRemovableKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeIsRootFileSystemKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeLocalizedFormatDescriptionKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeLocalizedNameKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeMaximumFileSizeKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeMountFromLocationKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeNameKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeResourceCountKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSubtypeKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsAccessPermissionsKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsAdvisoryFileLockingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsCasePreservedNamesKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsCaseSensitiveNamesKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsCompressionKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsExclusiveRenamingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsExtendedSecurityKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsFileCloningKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsFileProtectionKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsHardLinksKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsImmutableFilesKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsJournalingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsPersistentIDsKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsRenamingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsRootDirectoryDatesKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsSparseFilesKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsSwapRenamingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsSymbolicLinksKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsVolumeSizesKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeSupportsZeroRunsKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeTotalCapacityKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeTypeNameKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeURLForRemountingKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeURLKey;
FOUNDATION_EXPORT NSString *const NSURLVolumeUUIDStringKey;

NS_ASSUME_NONNULL_END
