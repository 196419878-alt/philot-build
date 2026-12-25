// iOS native backend for TapTap device OAuth login + bundle ID inspection.
// Replaces the Android Java bridge (Cloud.java) on Apple platforms using NSURLSession + CommonCrypto.
#import <Foundation/Foundation.h>
#import <CommonCrypto/CommonHMAC.h>
#include <string.h>

// Symbols provided by main.cpp and cloud.cpp (kept decoupled from platform.h to avoid SDK header clashes)
void pm_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void cloudPush(int id, int kind, const char* a, const char* b);

namespace {

enum {
    EV_FAIL = -1,
    EV_CANCELLED = 0,
    EV_DONE = 1,
    EV_QR = 2,
    EV_PROGRESS = 3,
    EV_TOKEN = 4,
    EV_UID = 5,
};

static NSString* const kClientId = @"rAK3FfdieFob2Nn8Am";
static NSString* const kLcKey = @"Qr9AEqtuoSVS3zeD6iVbM4ZC0AtkJcQ89tywVyi0";
static NSString* const kLcBase = @"https://rak3ffdi.cloud.tds1.tapapis.cn/1.1/";
static NSString* const kTapUA = @"TapTapAndroidSDK/3.16.5";
static NSString* const kLcUA = @"LeanCloud-CSharp-SDK/1.0.3";

static int g_currentJob = 0;
static int g_langEn = 0;

static NSString* L(NSString* zh, NSString* en) {
    return __atomic_load_n(&g_langEn, __ATOMIC_ACQUIRE) ? en : zh;
}

static bool jobActive(int jobId) {
    return __atomic_load_n(&g_currentJob, __ATOMIC_ACQUIRE) == jobId;
}

static void pushEvent(int jobId, int kind, NSString* a, NSString* b) {
    cloudPush(jobId, kind, a ? a.UTF8String : nullptr, b ? b.UTF8String : nullptr);
}

static NSString* storageDir() {
    NSArray<NSString*>* dirs = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
    NSString* base = dirs.firstObject ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support"];
    NSString* dir = [base stringByAppendingPathComponent:@"PhilotMod"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    return dir;
}

static NSString* tokenPath() {
    return [storageDir() stringByAppendingPathComponent:@"PhilotCloud.txt"];
}

static NSString* deviceIdPath() {
    return [storageDir() stringByAppendingPathComponent:@"PhilotCloudDevice.txt"];
}

static NSString* loadSavedToken() {
    NSString* s = [NSString stringWithContentsOfFile:tokenPath() encoding:NSUTF8StringEncoding error:nil];
    s = [s stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    return (s.length >= 20) ? s : nil;
}

static void saveToken(NSString* token) {
    if (!token || token.length == 0) {
        [[NSFileManager defaultManager] removeItemAtPath:tokenPath() error:nil];
    } else {
        [token writeToFile:tokenPath() atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }
}

static NSString* loadOrCreateDeviceId() {
    NSString* s = [NSString stringWithContentsOfFile:deviceIdPath() encoding:NSUTF8StringEncoding error:nil];
    s = [s stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (s.length < 8) {
        s = [[[NSUUID UUID] UUIDString] stringByReplacingOccurrencesOfString:@"-" withString:@""];
        [s writeToFile:deviceIdPath() atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }
    return s;
}

static NSString* urlEncode(NSString* s) {
    NSMutableCharacterSet* allowed = [[NSCharacterSet URLQueryAllowedCharacterSet] mutableCopy];
    [allowed removeCharactersInString:@"!*'();:@&=+$,/?%#[] "];
    return [s stringByAddingPercentEncodingWithAllowedCharacters:allowed] ?: @"";
}

struct HttpResp {
    NSInteger code;
    NSData* body;
    NSError* error;
};

static HttpResp httpSync(NSString* method, NSString* urlStr, NSDictionary<NSString*, NSString*>* headers, NSData* body) {
    HttpResp res = {0, nil, nil};
    NSURL* url = [NSURL URLWithString:urlStr];
    if (!url) return res;
    NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url
                                                       cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                   timeoutInterval:20.0];
    req.HTTPMethod = method;
    for (NSString* k in headers) {
        [req setValue:headers[k] forHTTPHeaderField:k];
    }
    if (body) req.HTTPBody = body;

    NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    cfg.timeoutIntervalForRequest = 15.0;
    cfg.timeoutIntervalForResource = 25.0;
    NSURLSession* sess = [NSURLSession sessionWithConfiguration:cfg];

    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block NSInteger statusCode = 0;
    __block NSData* respData = nil;
    __block NSError* respErr = nil;

    NSURLSessionDataTask* task = [sess dataTaskWithRequest:req
                                         completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
        if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
            statusCode = ((NSHTTPURLResponse*)response).statusCode;
        }
        respData = data;
        respErr = error;
        dispatch_semaphore_signal(sem);
    }];
    [task resume];
    dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(25 * NSEC_PER_SEC)));
    [sess finishTasksAndInvalidate];

    res.code = statusCode;
    res.body = respData;
    res.error = respErr;
    return res;
}

static NSDictionary* parseJson(NSData* data) {
    if (!data || data.length == 0) return nil;
    id obj = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    return [obj isKindOfClass:[NSDictionary class]] ? (NSDictionary*)obj : nil;
}

static NSString* bodyHead(NSData* data) {
    if (!data || data.length == 0) return @"";
    NSString* s = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (!s) return @"";
    s = [s stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
    return s.length > 120 ? [[s substringToIndex:120] stringByAppendingString:@"..."] : s;
}

static NSString* tapMacHeader(NSString* kid, NSString* macKey, NSString* method, NSString* pathQuery, NSString* host) {
    long long ts = (long long)[[NSDate date] timeIntervalSince1970];
    uint32_t nonce = arc4random();
    NSString* payload = [NSString stringWithFormat:@"%lld\n%u\n%@\n%@\n%@\n443\n\n", ts, nonce, method, pathQuery, host];
    NSData* keyData = [macKey dataUsingEncoding:NSUTF8StringEncoding];
    NSData* msgData = [payload dataUsingEncoding:NSUTF8StringEncoding];
    unsigned char digest[CC_SHA1_DIGEST_LENGTH];
    CCHmac(kCCHmacAlgSHA1, keyData.bytes, keyData.length, msgData.bytes, msgData.length, digest);
    NSData* sigData = [NSData dataWithBytes:digest length:sizeof(digest)];
    NSString* sig = [sigData base64EncodedStringWithOptions:0];
    return [NSString stringWithFormat:@"MAC id=\"%@\",ts=\"%lld\",nonce=\"%u\",mac=\"%@\"", kid, ts, nonce, sig];
}

static NSDictionary<NSString*, NSString*>* lcHeaders(NSString* sessionToken) {
    if (!sessionToken) {
        return @{
            @"X-LC-Id": kClientId,
            @"X-LC-Key": kLcKey,
            @"User-Agent": kLcUA,
            @"Content-Type": @"application/json",
            @"Accept": @"application/json",
        };
    }
    return @{
        @"X-LC-Id": kClientId,
        @"X-LC-Key": kLcKey,
        @"User-Agent": kLcUA,
        @"Accept": @"application/json",
        @"X-LC-Session": sessionToken,
    };
}

static NSDictionary* fetchUsersMe(NSString* token, NSString** outError) {
    HttpResp r = httpSync(@"GET", [kLcBase stringByAppendingString:@"users/me"], lcHeaders(token), nil);
    if (r.error) {
        if (outError) *outError = r.error.localizedDescription;
        return nil;
    }
    NSDictionary* j = parseJson(r.body);
    if (r.code == 200 && [j[@"objectId"] isKindOfClass:[NSString class]] && [j[@"objectId"] length] > 0) {
        return j;
    }
    if (r.code >= 400 && r.code < 500) {
        return nil;  // expired / invalid token
    }
    if (outError) {
        *outError = [NSString stringWithFormat:@"HTTP %ld %@", (long)r.code, bodyHead(r.body)];
    }
    return nil;
}

static void runLoginJob(int jobId) {
    @autoreleasepool {
        NSString* token = loadSavedToken();
        NSDictionary* me = nil;
        NSString* meErr = nil;

        if (token) {
            pushEvent(jobId, EV_PROGRESS, nil, L(@"正在连接云端…", @"Connecting…"));
            me = fetchUsersMe(token, &meErr);
            if (!jobActive(jobId)) {
                pushEvent(jobId, EV_CANCELLED, nil, nil);
                return;
            }
            if (!me && !meErr) {
                saveToken(nil);
                token = nil;
            } else if (!me && meErr) {
                pushEvent(jobId, EV_FAIL, nil, meErr);
                return;
            }
        }

        NSString* openId = @"";
        if (!token) {
            pushEvent(jobId, EV_PROGRESS, nil, L(@"正在向 TapTap 申请登录授权…", @"Asking TapTap for login authorization…"));
            NSString* devId = loadOrCreateDeviceId();
            NSString* infoJson = [NSString stringWithFormat:@"{\"device_id\":\"%@\"}", devId];
            NSString* encInfo = urlEncode(infoJson);
            NSDictionary* tapHeaders = @{
                @"Content-Type": @"application/x-www-form-urlencoded",
                @"User-Agent": kTapUA,
            };
            NSArray<NSString*>* codeUrls = @[
                @"https://www.taptap.cn/oauth2/v1/device/code",
                @"https://accounts.tapapis.cn/oauth2/v1/device/code",
            ];
            NSString* reqStr = [NSString stringWithFormat:
                @"client_id=%@&response_type=device_code&scope=basic_info&version=1.2.0&platform=unity&info=%@",
                kClientId, encInfo];
            NSData* reqBody = [reqStr dataUsingEncoding:NSUTF8StringEncoding];

            NSDictionary* data = nil;
            NSString* lastErr = @"unknown";
            for (NSString* u in codeUrls) {
                if (!jobActive(jobId)) {
                    pushEvent(jobId, EV_CANCELLED, nil, nil);
                    return;
                }
                HttpResp r = httpSync(@"POST", u, tapHeaders, reqBody);
                if (r.error) {
                    lastErr = r.error.localizedDescription ?: @"network error";
                    continue;
                }
                NSDictionary* j = parseJson(r.body);
                id d = [j[@"success"] boolValue] ? j[@"data"] : nil;
                if ([d isKindOfClass:[NSDictionary class]] && [d[@"device_code"] isKindOfClass:[NSString class]] && [d[@"device_code"] length] > 0) {
                    data = (NSDictionary*)d;
                    break;
                }
                lastErr = [NSString stringWithFormat:@"HTTP %ld %@", (long)r.code, bodyHead(r.body)];
            }
            if (!data) {
                pushEvent(jobId, EV_FAIL, nil, [NSString stringWithFormat:@"TapTap device_code failed (%@)", lastErr]);
                return;
            }

            NSString* devCode = data[@"device_code"];
            NSString* link = [data[@"qrcode_url"] isKindOfClass:[NSString class]] ? data[@"qrcode_url"] : @"";
            if (link.length == 0 && [data[@"verification_url"] isKindOfClass:[NSString class]]) {
                link = data[@"verification_url"];
            }
            NSInteger interval = MAX(2, [data[@"interval"] integerValue] ?: 5);
            NSInteger expiresIn = [data[@"expires_in"] integerValue] ?: 300;
            if (!jobActive(jobId)) {
                pushEvent(jobId, EV_CANCELLED, nil, nil);
                return;
            }
            pushEvent(jobId, EV_QR, link, nil);

            NSTimeInterval deadline = [[NSDate date] timeIntervalSince1970] + (NSTimeInterval)expiresIn;
            NSString* pollStr = [NSString stringWithFormat:
                @"grant_type=device_token&client_id=%@&secret_type=hmac-sha-1&code=%@&version=1.0&platform=unity&info=%@",
                kClientId, urlEncode(devCode), encInfo];
            NSData* pollBody = [pollStr dataUsingEncoding:NSUTF8StringEncoding];
            NSArray<NSString*>* tokenUrls = @[
                @"https://www.taptap.com/oauth2/v1/token",
                @"https://accounts.tapapis.cn/oauth2/v1/token",
            ];

            NSUInteger hostIdx = 0;
            int netErrors = 0;
            bool scanned = false;
            NSDictionary* tokData = nil;

            while (!tokData) {
                NSTimeInterval waitEnd = [[NSDate date] timeIntervalSince1970] + (NSTimeInterval)interval;
                while ([[NSDate date] timeIntervalSince1970] < waitEnd) {
                    if (!jobActive(jobId)) {
                        pushEvent(jobId, EV_CANCELLED, nil, nil);
                        return;
                    }
                    [NSThread sleepForTimeInterval:0.2];
                }
                if ([[NSDate date] timeIntervalSince1970] > deadline) {
                    pushEvent(jobId, EV_FAIL, nil, L(@"授权已过期，请重试", @"Authorization expired"));
                    return;
                }
                HttpResp r = httpSync(@"POST", tokenUrls[hostIdx], tapHeaders, pollBody);
                NSDictionary* j = r.error ? nil : parseJson(r.body);
                if (!j) {
                    if (++netErrors >= 3) {
                        if (hostIdx + 1 < tokenUrls.count) {
                            hostIdx++;
                            netErrors = 0;
                            continue;
                        }
                        NSString* err = r.error ? r.error.localizedDescription : [NSString stringWithFormat:@"HTTP %ld", (long)r.code];
                        pushEvent(jobId, EV_FAIL, nil, err);
                        return;
                    }
                    continue;
                }
                netErrors = 0;
                if (!jobActive(jobId)) {
                    pushEvent(jobId, EV_CANCELLED, nil, nil);
                    return;
                }
                NSDictionary* d = [j[@"data"] isKindOfClass:[NSDictionary class]] ? j[@"data"] : nil;
                if ([j[@"success"] boolValue] && d && [d[@"mac_key"] isKindOfClass:[NSString class]] && [d[@"mac_key"] length] > 0) {
                    tokData = d;
                    break;
                }
                NSString* errCode = [d[@"error"] isKindOfClass:[NSString class]] ? d[@"error"] : @"";
                if ([errCode isEqualToString:@"authorization_pending"]) continue;
                if ([errCode isEqualToString:@"authorization_waiting"]) {
                    if (!scanned) {
                        pushEvent(jobId, EV_PROGRESS, nil, L(@"请在 TapTap 里确认授权…", @"Confirm authorization in TapTap…"));
                        scanned = true;
                    }
                    continue;
                }
                if ([errCode isEqualToString:@"slow_down"]) {
                    interval += 2;
                    continue;
                }
                if ([errCode isEqualToString:@"expired_token"] || [errCode isEqualToString:@"invalid_grant"]) {
                    pushEvent(jobId, EV_FAIL, nil, L(@"授权已过期，请重试", @"Authorization expired"));
                    return;
                }
                if ([errCode isEqualToString:@"access_denied"]) {
                    pushEvent(jobId, EV_FAIL, nil, L(@"TapTap 拒绝了授权", @"Authorization declined in TapTap"));
                    return;
                }
            }

            pushEvent(jobId, EV_PROGRESS, nil, L(@"已授权，正在登录云存档…", @"Authorized; signing in to save server…"));
            NSString* kid = [tokData[@"kid"] isKindOfClass:[NSString class]] ? tokData[@"kid"] : @"";
            NSString* macKey = [tokData[@"mac_key"] isKindOfClass:[NSString class]] ? tokData[@"mac_key"] : @"";
            NSString* access = [tokData[@"access_token"] isKindOfClass:[NSString class]] && [tokData[@"access_token"] length] > 0
                ? tokData[@"access_token"] : kid;

            NSString* pathQ = [NSString stringWithFormat:@"/account/basic-info/v1?client_id=%@", kClientId];
            NSDictionary* infoHeaders = @{
                @"User-Agent": kTapUA,
                @"Authorization": tapMacHeader(kid, macKey, @"GET", pathQ, @"open.tapapis.cn"),
            };
            HttpResp ir = httpSync(@"GET", [@"https://open.tapapis.cn" stringByAppendingString:pathQ], infoHeaders, nil);
            NSDictionary* ij = parseJson(ir.body);
            NSDictionary* acc = [ij[@"data"] isKindOfClass:[NSDictionary class]] ? ij[@"data"] : nil;
            openId = [acc[@"openid"] isKindOfClass:[NSString class]] ? acc[@"openid"] : @"";
            NSString* unionId = [acc[@"unionid"] isKindOfClass:[NSString class]] ? acc[@"unionid"] : @"";
            if (openId.length == 0) {
                pushEvent(jobId, EV_FAIL, nil, [NSString stringWithFormat:@"TapTap account info failed (HTTP %ld)", (long)ir.code]);
                return;
            }

            NSDictionary* authPayload = @{
                @"authData": @{
                    @"taptap": @{
                        @"kid": kid,
                        @"access_token": access,
                        @"token_type": @"mac",
                        @"mac_key": macKey,
                        @"mac_algorithm": @"hmac-sha-1",
                        @"openid": openId,
                        @"unionid": unionId,
                    }
                }
            };
            NSData* authData = [NSJSONSerialization dataWithJSONObject:authPayload options:0 error:nil];
            HttpResp lr = httpSync(@"POST", [kLcBase stringByAppendingString:@"users"], lcHeaders(nil), authData);
            NSDictionary* lj = parseJson(lr.body);
            token = [lj[@"sessionToken"] isKindOfClass:[NSString class]] ? lj[@"sessionToken"] : nil;
            if (!token || token.length == 0) {
                pushEvent(jobId, EV_FAIL, nil, [NSString stringWithFormat:@"LeanCloud login failed (HTTP %ld)", (long)lr.code]);
                return;
            }

            me = fetchUsersMe(token, &meErr);
            if (!me) {
                pushEvent(jobId, EV_FAIL, nil, meErr ?: L(@"云端不认该账号凭证", @"Server refused account token"));
                return;
            }
        }

        saveToken(token);
        if (!jobActive(jobId)) {
            pushEvent(jobId, EV_CANCELLED, nil, nil);
            return;
        }
        NSString* objectId = [me[@"objectId"] isKindOfClass:[NSString class]] ? me[@"objectId"] : @"";
        NSString* nick = [me[@"nickname"] isKindOfClass:[NSString class]] ? me[@"nickname"] : @"";
        NSString* uidPair = [NSString stringWithFormat:@"%@\u0001%@", openId, objectId];
        pushEvent(jobId, EV_UID, uidPair, nil);
        pushEvent(jobId, EV_TOKEN, token, nick);

        int expected = jobId;
        __atomic_compare_exchange_n(&g_currentJob, &expected, 0, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    }
}

}  // namespace

const char* iosBundleId() {
    static char g_bid[256] = {0};
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        @autoreleasepool {
            NSString* bid = [[NSBundle mainBundle] bundleIdentifier];
            if (bid && bid.UTF8String) {
                strlcpy(g_bid, bid.UTF8String, sizeof(g_bid));
            }
        }
    });
    return g_bid;
}

void iosCloudSetLang(bool en) {
    __atomic_store_n(&g_langEn, en ? 1 : 0, __ATOMIC_RELEASE);
}

bool iosCloudStart(int id) {
    __atomic_store_n(&g_currentJob, id, __ATOMIC_RELEASE);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        runLoginJob(id);
    });
    pm_log("cloud_ios: login job %d dispatched", id);
    return true;
}

void iosCloudCancel() {
    __atomic_store_n(&g_currentJob, 0, __ATOMIC_RELEASE);
}

void iosCloudForget() {
    @autoreleasepool {
        saveToken(nil);
    }
    pm_log("cloud_ios: saved sessionToken cleared");
}
