# Compare two benchmark runs

Use this guide to find out whether a change in a benchmark result is real or noise. For example,
to check a result before you keep it, or to measure the effect of a code change. To make the
result files, see [Run the benchmark](run-the-benchmark.md).

## Make two comparable runs

1. Run the benchmark twice, with the same options, on the same machine. To check one result, make
   the second run on a different day.
2. Compare the `#` header lines of the two result files. The CPU, compiler, library versions,
   timing values, threads and filters must be the same. Only the start time and the conversion
   line can differ.
3. Make sure that the two files use the same stem names. Results from older builds name the
   Boost.JSON files `boost-json/<name>` and the samples `<name>`; now they are
   `boost-json-data/<name>` and `benchmark-data/<name>`. Rename them in the older file first.

## Compare the rows

1. Print the `rel_time` of each row in the two files, with the change in percent, the largest
   changes first:

   ```sh
   awk '/^#/ || $1 == "input" || $7 == "-" { next }
        { key = $1 " " $2 " " $3 }
        FNR == NR { first[key] = $7; next }
        key in first {
            change = ($7 / first[key] - 1) * 100
            printf "%+7.1f%%  %-30s %-5s %-28s %8s %8s\n", change, $1, $2, $3, first[key], $7 }' \
       result-a.txt result-b.txt | sort -g -r -k1 | awk '{ print } NR == 20 { exit }'
   ```

   Use `sort -g -k1` to see the largest decreases.
2. For each row of interest, read the change:
   - **Parser files** (the `boost-json-data/` inputs): a change of less than about 11% is noise.
   - **Samples**: one sample can change by up to 3× between runs (see
     [Benchmarks: Fresh memory](../../explanation/benchmarks.md#fresh-memory)). Compare the
     geometric mean of a row over all 7 samples, not one sample. This prints the geometric mean
     of `rel_time` over the inputs directly in `benchmark-data/`. Run it for each file:

     ```sh
     awk '/^#/ || $1 == "input" || $7 == "-" || $1 !~ /^benchmark-data\/[^\/]*$/ { next }
          { key = $2 " " $3; sum[key] += log($7); n[key]++ }
          END { for (key in sum) printf "%-34s %8.3f\n", key, exp(sum[key] / n[key]) }' \
         result-a.txt | sort
     ```
3. Keep a result when the two runs agree within the `spread` column of their rows. If they do
   not, make a third run.

## Related

- [Run the benchmark](run-the-benchmark.md)
- [`benchmark` reference: Result file](../../reference/benchmark.md#result-file): the columns
- [Benchmarks: How much to trust a number](../../explanation/benchmarks.md#how-much-to-trust-a-number)
