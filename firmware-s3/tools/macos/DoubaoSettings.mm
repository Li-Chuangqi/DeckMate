// Narrow adapter for the installed IME's MMKV/NSKeyedArchive settings snapshot.
// MMKV owns file format, CRC and cross-process locks. No credential stores opened.
#import <Foundation/Foundation.h>
#include "MMKV.h"
#include <cstdio>
#include <stdexcept>
#include <sys/stat.h>
using namespace mmkv;

static NSSet *allowed() {
    return [NSSet setWithArray:@[@"selectedMicrophoneId", @"asrLongPressShortcutKeyCode", @"asrLongPressShortcutModifierFlags", @"asrLongPressShortcutKeyDisplay", @"isGloableASRShortcutEnable", @"isStartASRShortcutEnable"]];
}
static NSDictionary *snapshot(MMKV *kv) {
    id object = kv->getObject(@"d", [NSDictionary class]);
    if (![object isKindOfClass:[NSDictionary class]]) throw std::runtime_error("settings_archive_invalid");
    return object;
}
int main(int argc, char **argv) { @autoreleasepool {
    MMKV *kv = nullptr; bool locked = false;
    @try { try {
        if (argc != 2 || (strcmp(argv[1], "inspect") && strcmp(argv[1], "patch"))) throw std::runtime_error("invalid_operation");
        bool writing = !strcmp(argv[1], "patch");
        NSString *root = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/DoubaoIme/.com.apple.xpc.activityd"];
        if (![[NSFileManager defaultManager] fileExistsAtPath:[root stringByAppendingPathComponent:@"com.apple.xpc.activity"]]) throw std::runtime_error("doubao_not_installed");
        MMKV::initializeMMKV(root.UTF8String, MMKVLogNone);
        kv = MMKV::mmkvWithID("com.apple.xpc.activity", writing ? MMKV_MULTI_PROCESS : (MMKV_MULTI_PROCESS | MMKV_READ_ONLY));
        if (!kv) throw std::runtime_error("settings_open_failed");
        kv->lock(); locked = true;
        NSDictionary *original = snapshot(kv);
        NSMutableDictionary *next = [original mutableCopy];
        NSMutableArray *changed = [NSMutableArray array];
        NSDictionary *requested = @{};
        if (writing) {
            NSData *input = [[NSFileHandle fileHandleWithStandardInput] readDataToEndOfFile];
            if (input.length > 8192) throw std::runtime_error("patch_too_large");
            id request = [NSJSONSerialization JSONObjectWithData:input options:0 error:nil];
            if (![request isKindOfClass:[NSDictionary class]] || ![request[@"patch"] isKindOfClass:[NSDictionary class]]) throw std::runtime_error("invalid_patch");
            NSDictionary *patch = request[@"patch"];
            requested = patch;
            for (NSString *key in request[@"expect"]) {
                if (![allowed() containsObject:key] || ![original[key] isEqual:request[@"expect"][key]]) throw std::runtime_error("settings_changed_by_user");
            }
            for (NSString *key in patch) {
                if (![allowed() containsObject:key] || !original[key] || !([patch[key] isKindOfClass:[NSString class]] || [patch[key] isKindOfClass:[NSNumber class]])) throw std::runtime_error("setting_not_allowed");
                if (![original[key] isEqual:patch[key]]) { next[key] = patch[key]; [changed addObject:key]; }
            }
            if (changed.count) {
                if (!kv->set((NSObject<NSCoding> *)next, @"d")) throw std::runtime_error("settings_write_failed");
                kv->sync();
                if (![snapshot(kv) isEqual:next]) throw std::runtime_error("settings_verify_failed");
            }
        }
        NSMutableDictionary *safe = [NSMutableDictionary dictionary];
        for (NSString *key in allowed()) if (next[key]) safe[key] = next[key];
        kv->unlock(); locked = false;
        for (NSString *key in changed) [[NSDistributedNotificationCenter defaultCenter] postNotificationName:key object:nil userInfo:nil deliverImmediately:YES];
        NSDistributedNotificationCenter *notifications = [NSDistributedNotificationCenter defaultCenter];
        if (requested[@"selectedMicrophoneId"]) {
            [notifications postNotificationName:@"DoubaoImeSettings.selectedMicrophoneId" object:next[@"selectedMicrophoneId"] userInfo:@{@"selectedMicrophoneId":next[@"selectedMicrophoneId"]} deliverImmediately:YES];
        }
        if (requested[@"asrLongPressShortcutKeyCode"] || requested[@"asrLongPressShortcutModifierFlags"]) {
            NSDictionary *binding = @{@"keyCode":next[@"asrLongPressShortcutKeyCode"], @"modifierFlags":next[@"asrLongPressShortcutModifierFlags"], @"display":next[@"asrLongPressShortcutKeyDisplay"]};
            [notifications postNotificationName:@"DoubaoImeSettings.asrLongPressShortcutKeyNotification" object:nil userInfo:binding deliverImmediately:YES];
        }
        if (requested[@"isGloableASRShortcutEnable"]) {
            [notifications postNotificationName:@"DoubaoImeSettings.enableGloableASRShortcutNotification" object:nil userInfo:@{@"enable":next[@"isGloableASRShortcutEnable"]} deliverImmediately:YES];
        }
        NSData *json = [NSJSONSerialization dataWithJSONObject:@{@"settings":safe, @"changed":changed} options:0 error:nil];
        fwrite(json.bytes, 1, json.length, stdout); puts("");
        return 0;
    } catch (const std::exception &e) {
        if (locked && kv) kv->unlock();
        fprintf(stderr, "%s\n", e.what()); return 1;
    }} @catch (NSException *exception) {
        if (locked && kv) kv->unlock();
        fprintf(stderr, "settings_exception\n"); return 1;
    }
}}
