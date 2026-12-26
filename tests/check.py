"""Shared by the tests: counts checks, and says plainly what failed."""
import sys, traceback
from concurrent.futures import ThreadPoolExecutor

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


def together(*jobs, at_once=5):
    """Runs (function, argument, ...) side by side. One that breaks doesn't hide the others."""
    def one(job):
        try:
            job[0](*job[1:])
        except Exception:
            check(" ".join([job[0].__name__, *(str(a) for a in job[1:] if isinstance(a, (str, int)))]) + " ran to the end", False)
            traceback.print_exc()
    with ThreadPoolExecutor(at_once) as pool:
        list(pool.map(one, jobs))
