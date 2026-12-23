// Security: random bytes, and a keychain of generic passwords kept in Library/Keychain.plist.
#include "frameworks.h"

void host_random(void *p, int n);  // crypto.getRandomValues
id NSHomeDirectory(void);

id const kSecClass = @"class", kSecClassGenericPassword = @"genp", kSecAttrAccount = @"acct",
         kSecAttrService = @"svce", kSecAttrLabel = @"labl", kSecAttrAccessible = @"pdmn",
         kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly = @"cku", kSecAttrAccessibleWhenUnlocked = @"ak",
         kSecValueData = @"v_Data", kSecReturnData = @"r_Data", kSecReturnAttributes = @"r_Attributes",
         kSecMatchLimit = @"m_Limit", kSecMatchLimitOne = @"m_LimitOne";
const void *const kSecRandomDefault = 0;

int SecRandomCopyBytes(const void *rnd, size_t n, void *out) {
  (void)rnd;
  for (size_t i = 0; i < n; i += 65536) {
    host_random((char *)out + i, (int)(n - i < 65536 ? n - i : 65536));
  }
  return 0;
}

static id kcPath(void) {
  return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Keychain.plist"];
}

static id kcItems(void) {
  static id items;
  if (items) {
    return items;
  }
  id a = [NSArray arrayWithContentsOfFile:kcPath()];
  items = [[NSMutableArray alloc] init];
  for (id d in a) {
    [items addObject:[[d mutableCopy] autorelease]];
  }
  return items;
}

static void kcSave(void) {
  [[objc_lookUpClass("NSFileManager") defaultManager]
            createDirectoryAtPath:[kcPath() stringByDeletingLastPathComponent]
      withIntermediateDirectories:YES
                       attributes:nil
                            error:NULL];
  [kcItems() writeToFile:kcPath() atomically:YES];
}

static BOOL kcMatch(id item, id q) {
  id keys[4] = {kSecClass, kSecAttrAccount, kSecAttrService, kSecAttrLabel};
  for (int i = 0; i < 4; i++) {
    id k = keys[i];
    {
      id v = [q objectForKey:k];
      if (v && ![v isEqual:[item objectForKey:k]]) {
        return NO;
      }
    }
  }
  return YES;
}

int SecItemCopyMatching(id q, id *result) {
  for (id it in kcItems()) {
    if (kcMatch(it, q)) {
      if (result) {
        if ([[q objectForKey:kSecReturnAttributes] boolValue]) {
          id d = [it mutableCopy];
          if (![[q objectForKey:kSecReturnData] boolValue]) {
            [d removeObjectForKey:kSecValueData];
          }
          *result = d;
        } else if ([[q objectForKey:kSecReturnData] boolValue]) {
          *result = [[it objectForKey:kSecValueData] retain];
        } else {
          *result = nil;
        }
      }
      return 0;
    }
  }
  if (result) {
    *result = nil;
  }
  return -25300;  // errSecItemNotFound
}

int SecItemAdd(id attrs, id *result) {
  for (id it in kcItems()) {
    if (kcMatch(it, attrs)) {
      return -25299;  // errSecDuplicateItem
    }
  }
  id it = [[attrs mutableCopy] autorelease];
  for (id k in [it allKeys]) {
    if ([k hasPrefix:@"r_"] || [k hasPrefix:@"m_"]) {
      [it removeObjectForKey:k];
    }
  }
  [kcItems() addObject:it];
  kcSave();
  if (result) {
    *result = nil;
  }
  return 0;
}

int SecItemUpdate(id q, id changes) {
  BOOL any = NO;
  for (id it in kcItems()) {
    if (kcMatch(it, q)) {
      [it addEntriesFromDictionary:changes];
      any = YES;
    }
  }
  if (!any) {
    return -25300;
  }
  kcSave();
  return 0;
}

int SecItemDelete(id q) {
  id keep = [NSMutableArray array];
  BOOL any = NO;
  for (id it in kcItems()) {
    if (kcMatch(it, q)) {
      any = YES;
    } else {
      [keep addObject:it];
    }
  }
  if (!any) {
    return -25300;
  }
  [kcItems() setArray:keep];
  kcSave();
  return 0;
}
