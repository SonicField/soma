#!/usr/bin/env python3
"""
SOMA RB Tree Benchmark Runner

Loads and runs the SOMA red-black tree benchmark through the VM,
collecting timing data with proper statistical methodology.

Usage:
    python benchmarks/run_benchmark.py                    # Run benchmark
    python benchmarks/run_benchmark.py --profile          # Run with cProfile
    python benchmarks/run_benchmark.py --sizes 50 100     # Custom sizes
    python benchmarks/run_benchmark.py --runs 10          # Custom run count
"""

import sys
import os
import json
import time
import statistics
import argparse
import cProfile
import pstats
from pathlib import Path
from io import StringIO
from contextlib import redirect_stdout

# Add project root to path
project_root = Path(__file__).parent.parent
sys.path.insert(0, str(project_root))

from soma.vm import VM, compile_program
from soma.lexer import lex
from soma.parser import Parser


def load_benchmark_helpers(vm: VM):
    """Load the benchmark helper functions into the VM."""
    benchmark_path = Path(__file__).parent / "rbtree_benchmark.soma"
    with open(benchmark_path, "r") as f:
        source = f.read()
    vm.execute_code(source)


def run_stage(vm: VM, stage_code: str) -> float:
    """Run a benchmark stage, returning wall-clock time in seconds."""
    # Suppress any print output from the SOMA program
    captured = StringIO()
    start = time.perf_counter()
    with redirect_stdout(captured):
        vm.execute_code(stage_code)
    elapsed = time.perf_counter() - start
    return elapsed


def run_benchmark_suite(sizes: list[int], num_runs: int) -> dict:
    """
    Run the full benchmark suite.

    For each size N, runs multiple iterations of:
      1. Insert N keys
      2. Look up all N keys
      3. Remove half the keys (even-numbered)
      4. Check has for all N keys
      5. Validate RB tree invariants

    Returns a dict with timing results.
    """
    results = {
        "metadata": {
            "python_version": sys.version,
            "num_runs": num_runs,
            "sizes": sizes,
            "timestamp": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        },
        "benchmarks": {},
    }

    stages = ["insert", "lookup", "remove_half", "has_check", "validate"]

    for n in sizes:
        print(f"\n--- Benchmarking N={n} ({num_runs} runs) ---")
        size_results = {stage: [] for stage in stages}

        for run_idx in range(num_runs):
            # Create a fresh VM for each run
            vm = VM(load_stdlib=True)
            load_benchmark_helpers(vm)

            # Stage 1: Insert N keys -> leaves dict on AL
            t = run_stage(vm, f"{n} >bench.insert_n !bench.current_dict")
            size_results["insert"].append(t)

            # Stage 2: Lookup all N keys
            t = run_stage(vm, f"{n} bench.current_dict >bench.lookup_all !bench.current_dict")
            size_results["lookup"].append(t)

            # Stage 3: Remove half the keys
            t = run_stage(vm, f"{n} bench.current_dict >bench.remove_half !bench.current_dict")
            size_results["remove_half"].append(t)

            # Stage 4: Has-check all N keys
            t = run_stage(vm, f"{n} bench.current_dict >bench.has_check !bench.current_dict")
            size_results["has_check"].append(t)

            # Stage 5: Validate RB tree
            t = run_stage(vm, "bench.current_dict >bench.validate >drop")
            size_results["validate"].append(t)

            run_total = sum(size_results[s][-1] for s in stages)
            print(f"  Run {run_idx + 1}/{num_runs}: total {run_total:.4f}s")

        # Compute statistics for each stage
        bench_stats = {}
        for stage in stages:
            timings = size_results[stage]
            bench_stats[stage] = {
                "timings_s": timings,
                "median_s": statistics.median(timings),
                "mean_s": statistics.mean(timings),
                "stdev_s": statistics.stdev(timings) if len(timings) > 1 else 0.0,
                "min_s": min(timings),
                "max_s": max(timings),
            }

        # Total time per run
        totals = [
            sum(size_results[s][i] for s in stages) for i in range(num_runs)
        ]
        bench_stats["total"] = {
            "timings_s": totals,
            "median_s": statistics.median(totals),
            "mean_s": statistics.mean(totals),
            "stdev_s": statistics.stdev(totals) if len(totals) > 1 else 0.0,
            "min_s": min(totals),
            "max_s": max(totals),
        }

        results["benchmarks"][f"N={n}"] = bench_stats

        # Print summary for this size
        print(f"\n  Summary for N={n}:")
        for stage in stages + ["total"]:
            s = bench_stats[stage]
            cv = (s["stdev_s"] / s["mean_s"] * 100) if s["mean_s"] > 0 else 0
            print(f"    {stage:12s}: median={s['median_s']:.4f}s  mean={s['mean_s']:.4f}s  stdev={s['stdev_s']:.4f}s  CV={cv:.1f}%")

    return results


def run_profiled_benchmark(sizes: list[int], output_path: Path) -> str:
    """
    Run the benchmark under cProfile and save results.

    Returns the formatted stats string.
    """
    print(f"\n=== Running profiled benchmark (sizes={sizes}) ===")

    profiler = cProfile.Profile()
    profiler.enable()

    # Run with the largest size only for profiling
    n = max(sizes)
    vm = VM(load_stdlib=True)
    load_benchmark_helpers(vm)

    captured = StringIO()
    with redirect_stdout(captured):
        vm.execute_code(f"{n} >bench.insert_n !bench.current_dict")
        vm.execute_code(f"{n} bench.current_dict >bench.lookup_all !bench.current_dict")
        vm.execute_code(f"{n} bench.current_dict >bench.remove_half !bench.current_dict")
        vm.execute_code(f"{n} bench.current_dict >bench.has_check !bench.current_dict")
        vm.execute_code("bench.current_dict >bench.validate >drop")

    profiler.disable()

    # Format stats
    stats_stream = StringIO()
    stats = pstats.Stats(profiler, stream=stats_stream)
    stats.strip_dirs()
    stats.sort_stats("cumulative")
    stats.print_stats(50)

    stats_text = stats_stream.getvalue()

    # Also get top 10 by tottime
    stats_stream2 = StringIO()
    stats2 = pstats.Stats(profiler, stream=stats_stream2)
    stats2.strip_dirs()
    stats2.sort_stats("tottime")
    stats2.print_stats(10)

    top10_text = stats_stream2.getvalue()

    # Save profile data
    profiler.dump_stats(str(output_path / "benchmark.prof"))

    # Save text report
    report_path = output_path / "profile_report.txt"
    with open(report_path, "w") as f:
        f.write(f"SOMA RB Tree Benchmark Profile (N={n})\n")
        f.write(f"{'=' * 60}\n\n")
        f.write("Top 10 by total time:\n")
        f.write(top10_text)
        f.write(f"\n\nTop 50 by cumulative time:\n")
        f.write(stats_text)

    print(f"Profile saved to: {output_path / 'benchmark.prof'}")
    print(f"Text report saved to: {report_path}")
    print(f"\nTop 10 hotspots by total time:\n")
    print(top10_text)

    return top10_text


def main():
    parser = argparse.ArgumentParser(description="SOMA RB Tree Benchmark Runner")
    parser.add_argument(
        "--sizes",
        type=int,
        nargs="+",
        default=[100, 500, 1000],
        help="Dictionary sizes to benchmark (default: 100 500 1000)",
    )
    parser.add_argument(
        "--runs",
        type=int,
        default=5,
        help="Number of runs per size (default: 5)",
    )
    parser.add_argument(
        "--profile",
        action="store_true",
        help="Run with cProfile profiling",
    )
    parser.add_argument(
        "--output",
        type=str,
        default=None,
        help="Output directory for results (default: benchmarks/results/)",
    )

    args = parser.parse_args()

    # Set up output directory
    if args.output:
        output_dir = Path(args.output)
    else:
        output_dir = Path(__file__).parent / "results"
    output_dir.mkdir(parents=True, exist_ok=True)

    print("=" * 60)
    print("SOMA Red-Black Tree Benchmark")
    print("=" * 60)
    print(f"Sizes: {args.sizes}")
    print(f"Runs per size: {args.runs}")
    print(f"Output directory: {output_dir}")

    # Run timing benchmark
    results = run_benchmark_suite(args.sizes, args.runs)

    # Save JSON results
    json_path = output_dir / "benchmark_results.json"
    with open(json_path, "w") as f:
        json.dump(results, f, indent=2)
    print(f"\nJSON results saved to: {json_path}")

    # Run profiled benchmark if requested
    profile_text = None
    if args.profile:
        profile_text = run_profiled_benchmark(args.sizes, output_dir)

    # Compute variance check
    print("\n" + "=" * 60)
    print("Repeatability Check (< 10% CV target)")
    print("=" * 60)
    for size_key, bench in results["benchmarks"].items():
        total = bench["total"]
        cv = (total["stdev_s"] / total["mean_s"] * 100) if total["mean_s"] > 0 else 0
        status = "PASS" if cv < 10 else "FAIL"
        print(f"  {size_key}: CV={cv:.1f}% [{status}]")

    return results, profile_text


if __name__ == "__main__":
    main()
