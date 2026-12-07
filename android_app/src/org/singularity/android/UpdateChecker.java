package org.singularity.android;

import android.content.Context;
import android.content.pm.PackageInfo;
import java.io.BufferedReader;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;

/**
 * Checks GitHub Releases for cosmo-jar/Singularity-recompiled by tag_name
 * (modeled after cosmo-jar's UpdateCheckerService).
 */
final class UpdateChecker {
    static final String GITHUB_REPO = "cosmo-jar/Singularity-recompiled";
    static final String REPO_URL = "https://github.com/" + GITHUB_REPO;
    static final String RELEASES_URL = REPO_URL + "/releases";
    private static final String API_LATEST = "https://api.github.com/repos/" + GITHUB_REPO + "/releases/latest";

    enum Status { UPDATE_AVAILABLE, UP_TO_DATE, NO_RELEASES, ERROR }

    static final class Result {
        final Status status;
        final String currentVersion;
        final String remoteVersion;
        final String releaseName;
        final String downloadUrl;
        final String changelog;
        final String errorMessage;

        Result(Status status, String currentVersion, String remoteVersion, String releaseName,
               String downloadUrl, String changelog, String errorMessage) {
            this.status = status;
            this.currentVersion = currentVersion;
            this.remoteVersion = remoteVersion;
            this.releaseName = releaseName;
            this.downloadUrl = downloadUrl;
            this.changelog = changelog;
            this.errorMessage = errorMessage;
        }
    }

    private UpdateChecker() {}

    static String currentVersion(Context ctx) {
        try {
            PackageInfo pi = ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0);
            if (pi != null && pi.versionName != null && !pi.versionName.trim().isEmpty()) {
                return pi.versionName.trim();
            }
        } catch (Throwable ignored) {}
        return "0.2.16";
    }

    static Result checkNow(Context ctx) {
        String current = currentVersion(ctx);
        HttpURLConnection conn = null;
        try {
            URL url = new URL(API_LATEST);
            conn = (HttpURLConnection) url.openConnection();
            conn.setRequestMethod("GET");
            conn.setConnectTimeout(4500);
            conn.setReadTimeout(5500);
            conn.setInstanceFollowRedirects(true);
            conn.setRequestProperty("User-Agent", GITHUB_REPO + "/" + current + " (" + REPO_URL + ")");
            conn.setRequestProperty("Accept", "application/vnd.github+json");

            int code = conn.getResponseCode();
            if (code == 404) {
                return new Result(Status.NO_RELEASES, current, null, null, RELEASES_URL, null, null);
            }
            if (code != 200) {
                return new Result(Status.ERROR, current, null, null, RELEASES_URL, null, "HTTP " + code);
            }

            String body = readStream(conn.getInputStream());
            JSONObject json = new JSONObject(body);
            String tag = json.optString("tag_name", "").trim();
            if (tag.isEmpty()) {
                return new Result(Status.NO_RELEASES, current, null, null, RELEASES_URL, null, null);
            }
            String relName = json.optString("name", tag).trim();
            String htmlUrl = json.optString("html_url", RELEASES_URL).trim();
            if (htmlUrl.isEmpty()) htmlUrl = RELEASES_URL;

            /* Prefer direct .apk asset link if available? Keep html_url as primary so the user sees the GitHub release page,
               or use html_url just like Stellarity-Paper-Edition's UpdateCheckerService. */
            String apkUrl = null;
            JSONArray assets = json.optJSONArray("assets");
            if (assets != null) {
                for (int i = 0; i < assets.length(); i++) {
                    JSONObject a = assets.optJSONObject(i);
                    if (a == null) continue;
                    String aname = a.optString("name", "").toLowerCase(Locale.ROOT);
                    String dl = a.optString("browser_download_url", "");
                    if (aname.endsWith(".apk") && !dl.isEmpty()) {
                        apkUrl = dl;
                        break;
                    }
                }
            }
            String notes = json.optString("body", "").trim();
            if (notes.length() > 360) notes = notes.substring(0, 357).trim() + "…";
            String targetUrl = (apkUrl != null && !apkUrl.isEmpty()) ? htmlUrl : htmlUrl;

            if (isNewerVersion(tag, current)) {
                return new Result(Status.UPDATE_AVAILABLE, current, tag, relName, targetUrl, notes, null);
            }
            return new Result(Status.UP_TO_DATE, current, tag, relName, targetUrl, notes, null);
        } catch (Throwable e) {
            String msg = e.getMessage();
            return new Result(Status.ERROR, current, null, null, RELEASES_URL, null,
                (msg != null && !msg.isEmpty()) ? msg : e.getClass().getSimpleName());
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private static String readStream(InputStream in) throws Exception {
        StringBuilder sb = new StringBuilder();
        try (BufferedReader br = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8))) {
            String line;
            while ((line = br.readLine()) != null) sb.append(line).append('\n');
        }
        return sb.toString();
    }

    static boolean isNewerVersion(String remote, String current) {
        if (remote == null || current == null) return false;
        String cleanRemote = cleanVersion(remote);
        String cleanCurrent = cleanVersion(current);
        if (cleanRemote.isEmpty() || cleanCurrent.isEmpty()) return false;

        if (cleanRemote.equals(cleanCurrent)) {
            return isPreRelease(current) && !isPreRelease(remote);
        }

        int[] remoteParts = parseVersionNumbers(cleanRemote);
        int[] currentParts = parseVersionNumbers(cleanCurrent);
        int maxLen = Math.max(remoteParts.length, currentParts.length);
        for (int i = 0; i < maxLen; i++) {
            int r = i < remoteParts.length ? remoteParts[i] : 0;
            int c = i < currentParts.length ? currentParts[i] : 0;
            if (r > c) return true;
            if (r < c) return false;
        }
        return false;
    }

    static String cleanVersion(String v) {
        String s = v.trim();
        if (s.startsWith("v") || s.startsWith("V")) s = s.substring(1);
        int dash = s.indexOf('-');
        if (dash != -1) s = s.substring(0, dash);
        int plus = s.indexOf('+');
        if (plus != -1) s = s.substring(0, plus);
        return s.trim();
    }

    private static boolean isPreRelease(String v) {
        String low = v.toLowerCase(Locale.ROOT);
        return low.contains("-snapshot") || low.contains("-beta") || low.contains("-alpha") || low.contains("-rc");
    }

    private static int[] parseVersionNumbers(String clean) {
        String[] tokens = clean.split("\\.");
        int[] res = new int[tokens.length];
        for (int i = 0; i < tokens.length; i++) {
            String digits = tokens[i].replaceAll("[^0-9]", "");
            try {
                res[i] = digits.isEmpty() ? 0 : Integer.parseInt(digits);
            } catch (NumberFormatException e) {
                res[i] = 0;
            }
        }
        return res;
    }
}
