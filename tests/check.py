"""Shared by the tests: counts checks, and says plainly what failed."""
import sys, traceback

done, failed = 0, []


def check(what, ok, got=""):
    global done
    done += 1
    if not ok:
        failed.append(what)
        print(f"  FAILED: {what}  {str(got)[:400]}", flush=True)


def run(*tests):
    for t in tests:
        try:
            t()
        except Exception:
            check(t.__name__ + " ran to the end", False)
            traceback.print_exc()
    print(f"{sys.argv[0].split('test_')[-1][:-3]}: {done - len(failed)} of {done} checks passed", flush=True)
    sys.exit(bool(failed))
