
# reduce

The missing "reduce" operator for the coreutils.

### Building

```
make all
doas make install
```

### Example usage

Sum of word counts of all files:

     wc -l *.txt | reduce -+

Comma-separated list of files:

    ls . | reduce --join=,


