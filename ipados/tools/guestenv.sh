# source guestenv.sh: build iPadOS 27 guest programs on Linux against the stand-in SDK (/home/user/stubsdk).
export PATH=/home/user/tools/bin:/opt/unixnu-linux/CommandLineTools/usr/bin:$PATH
export UNIXNU_SDKROOT=/home/user/stubsdk UNIXNU_SDK_VERSION=27.0
export DROIDVM_IOS_TARGET=arm64e-apple-ios27.0
