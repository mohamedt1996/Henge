/* Hand-written open-source stand-in for CoreMotion (common core). Not Apple's header. */
#pragma once
#import <Foundation/Foundation.h>
typedef NS_ENUM(int, CMMagneticFieldCalibrationAccuracy) { CMMagneticFieldCalibrationAccuracyUncalibrated = -1,
    CMMagneticFieldCalibrationAccuracyLow, CMMagneticFieldCalibrationAccuracyMedium, CMMagneticFieldCalibrationAccuracyHigh };
typedef struct { CMMagneticField field; CMMagneticFieldCalibrationAccuracy accuracy; } CMCalibratedMagneticField;
typedef NS_OPTIONS(NSUInteger, CMAttitudeReferenceFrame) { CMAttitudeReferenceFrameXArbitraryZVertical = 1 << 0,
    CMAttitudeReferenceFrameXArbitraryCorrectedZVertical = 1 << 1, CMAttitudeReferenceFrameXMagneticNorthZVertical = 1 << 2,
    CMAttitudeReferenceFrameXTrueNorthZVertical = 1 << 3 };
FOUNDATION_EXPORT NSString *const CMErrorDomain;
#import <objcgen/CoreMotion+All.h>
