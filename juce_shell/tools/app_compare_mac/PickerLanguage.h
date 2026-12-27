#pragma once

#import <Foundation/Foundation.h>
#include "../../src/app_compare/PostHelperLanguage.h"
#include <cstdlib>

namespace hypha::app_compare::mac
{
// The picker's words follow the Hypha screen that opened it, not the system language.
inline NSString* pickerText (NSString* key, PostHelperScreenLanguage language)
{
    if (language == PostHelperScreenLanguage::english) return key; // the source text is the English one
    NSBundle* bundle = [NSBundle mainBundle];
    if (language == PostHelperScreenLanguage::japanese)
        if (NSString* path = [bundle pathForResource:@"ja" ofType:@"lproj"])
            bundle = [NSBundle bundleWithPath:path];
    return [bundle localizedStringForKey:key value:@"" table:nil];
}

inline NSString* pickerText (NSString* key)
{
    return pickerText (key, postHelperScreenLanguage (std::getenv (postHelperLanguageVariable)));
}
}

// The picker's call sites stay NSLocalizedString, which the screen text check reads.
#undef NSLocalizedString
#define NSLocalizedString(key, comment) hypha::app_compare::mac::pickerText (key)
