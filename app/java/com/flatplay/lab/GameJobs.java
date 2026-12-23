package com.flatplay.lab;

import android.annotation.TargetApi;
import android.app.job.JobInfo;
import android.app.job.JobScheduler;
import android.app.job.JobWorkItem;

import java.util.List;
import java.util.Map;

/**
 * What a game wants done later by a service of its own. Android looks for that service
 * among the installed apps and throws when it is not there, which ends the game: here it
 * is told that the job was not taken. Others go through.
 */
final class GameJobs extends JobScheduler {
    private final JobScheduler real;
    private final String game;

    GameJobs(JobScheduler real, String game) {
        this.real = real;
        this.game = game;
    }

    private boolean refused(JobInfo job) {
        if (!game.equals(job.getService().getPackageName())) return false;
        Report.step("not done later: " + job.getService().getClassName());
        return true;
    }

    @Override public int schedule(JobInfo job) { return refused(job) ? RESULT_FAILURE : real.schedule(job); }
    @Override public int enqueue(JobInfo job, JobWorkItem work) { return refused(job) ? RESULT_FAILURE : real.enqueue(job, work); }
    @Override public void cancel(int job) { real.cancel(job); }
    @Override public void cancelAll() { real.cancelAll(); }
    @Override public List<JobInfo> getAllPendingJobs() { return real.getAllPendingJobs(); }
    @Override public JobInfo getPendingJob(int job) { return real.getPendingJob(job); }
    // Of Android 14; the class itself only throws.
    @TargetApi(34) @Override public JobScheduler forNamespace(String name) { return new GameJobs(real.forNamespace(name), game); }
    @TargetApi(34) @Override public String getNamespace() { return real.getNamespace(); }
    @TargetApi(34) @Override public void cancelInAllNamespaces() { real.cancelInAllNamespaces(); }
    @TargetApi(34) @Override public Map<String, List<JobInfo>> getPendingJobsInAllNamespaces() { return real.getPendingJobsInAllNamespaces(); }
    @TargetApi(34) @Override public boolean canRunUserInitiatedJobs() { return real.canRunUserInitiatedJobs(); }
    @TargetApi(34) @Override public int getPendingJobReason(int job) { return real.getPendingJobReason(job); }
}
