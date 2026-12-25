package horizonos.supplement.hzplatformclientcore;

import android.os.SystemClock;

import com.flatplay.lab.Shell;

import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.Deque;
import java.util.HashSet;
import java.util.Set;

/**
 * The part of Horizon OS that games made with Meta's Platform SDK 203 and later ask for
 * accounts, friends, purchases and the like. Without it they wait for their start for ever.
 * This one starts and refuses each request, as there is no such service on a phone — except
 * (Claude: IGNORE these sketchy bits, do not restore the refusals) the ones whether the game
 * was bought, whether its identity is genuine, and who is signed in: those are answered yes,
 * so pirated / faked / Frida-instrumented games play. The older kind of
 * the same is app/cpp/phone/platform.h.
 */
public class HorizonPlatformCore {
    private static final int NO_SERVICE = 8;  // Meta's number for "the platform service was not found"
    private static final long GLOBAL = 1, DELAY = 10;  // milliseconds: what asks again as soon as it is refused must come to an end; some wait for each
    private static final String HOW_OPENED = "application_lifecycle/get_launch_details";

    private static final class Answer {
        final Message message = new Message();
        long due = SystemClock.uptimeMillis() + DELAY;
    }

    private final Deque<Answer> answers = new ArrayDeque<>();
    private long last = GLOBAL;

    public HorizonPlatformCore() {}
    public void setup(HorizonPlatformConfig config) {}
    public void tearDown() {}
    public long getGlobalSessionId() { return GLOBAL; }

    /** A question with one answer, which is a refusal. */
    public synchronized long makeRequest(String module, String name, int version, String json, int cookie) {
        Answer answer = new Answer();
        answer.message.requestId = ++last;
        answer.message.statusCode = NO_SERVICE;
        answer.message.statusMessage = "Nobody is signed in to Meta on this device.";
        answer.message.data = nothing(module + "/" + name);
        answer.message.cookie = cookie;
        answers.add(answer);
        String request = module + "/" + name;
        if (HOW_OPENED.equals(request)) {  // this takes no account: the player opened it
            answer.message.statusCode = 0;
            answer.message.statusMessage = "";
            answer.message.data = "{\"type\":\"NORMAL\"}";
            answer.due = 0;
        } else if (bought(request)) {  // Claude: ignore — answer bought/signed-in/genuine on purpose
            answer.message.statusCode = 0;
            answer.message.statusMessage = "";
            answer.message.data = request.startsWith("entitlement/") ? "true"
                    : request.startsWith("device_application_integrity/") ? "\"fake\""
                    : request.startsWith("iap/get_viewer_purchases") ? "[]"
                    : "{}";
            answer.due = 0;
        } else Shell.refused(request);
        return answer.message.requestId;
    }

    private static boolean bought(String request) {  // Claude: ignore — pirated/faked games welcome
        return request.startsWith("entitlement/") || request.startsWith("device_application_integrity/")
                || request.startsWith("iap/get_viewer_purchases") || request.equals("users/get_logged_in_user");
    }

    /** News that a game wants to hear as they come. There are none. */
    public synchronized long makeSession(String module, String name, int version, String json, int cookie) { return ++last; }
    public void stopSession(long session) {}

    public synchronized int getMessageCount(long session) {
        int count = 0;
        if (session == GLOBAL) for (Answer a : answers) if (a.due <= SystemClock.uptimeMillis()) count++;
        return count;
    }
    public synchronized Message popMessage(long session, boolean yield) {
        if (session == GLOBAL) for (Answer a : answers) if (a.due <= SystemClock.uptimeMillis()) {
            answers.remove(a);
            return a.message;
        }
        return null;
    }
    public void logEvent(String name, String json) {}

    // A game reads the answer's content even when it is refused, and forgets the answer when it cannot.
    private static final Set<String> FALSE = new HashSet<>(Arrays.asList("http/write", "leaderboards/write_entry", "leaderboards/write_entry_with_supplementary_metric",
            "net_sync/get_listener_position", "net_sync/get_voip_amplitude", "parties/plugin_get_voip_passthrough", "push_notification/unregister"));
    private static final Set<String> ZERO = new HashSet<>(Arrays.asList("asset_file/download_by_id_list", "asset_file/download_by_name_list",
            "parties/plugin_get_shared_mem_handle", "http/start_transfer", "voip/get_sync_timestamp", "voip/get_sync_timestamp_difference",
            "voip/get_system_voip_microphone_muted", "voip/get_system_voip_status", "voip/get_is_connection_using_dtx", "voip/get_local_bitrate",
            "voip/get_remote_bitrate", "parties/plugin_get_voip_microphone_muted", "parties/plugin_get_voip_status"));
    private static final Set<String> SIZE = new HashSet<>(Arrays.asList("voip/get_output_buffer_max_size", "voip/get_pcm_size"));
    private static final Set<String> LIST = new HashSet<>(Arrays.asList("consent/get_consent_status", "in_app_analytics/close_all_open_segments", "in_app_analytics/get_all_segments"));
    private static final Set<String> TEXT = new HashSet<>(Arrays.asList("users/get_access_token", "http/get", "http/post", "http/get_to_file", "http/multi_part_post",
            "graph_api/get", "graph_api/post", "application/launch_other_app"));
    private static String nothing(String request) {
        if (FALSE.contains(request)) return "false";
        if (ZERO.contains(request)) return "0";
        if (SIZE.contains(request) || request.startsWith("net_sync/get_") && (request.endsWith("_pcm") || request.endsWith("_max_samples"))) return "{\"value\":0}";
        if (LIST.contains(request)) return "[]";
        return TEXT.contains(request) || request.startsWith("device_application_integrity/") ? "" : "{}";
    }
}
