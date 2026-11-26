' Standard cell registry; implementations live in stdlib/base.
- stdlib/base

+ weft/stdlib
  = /sys/lede (pails/t "Standard cells")

  + count
    = /sys/weft (pails/q 'count)
    = /sys/lede (pails/t "Count the input's children")

  + sum
    = /sys/weft (pails/q 'sum)
    = /sys/lede (pails/t "Sum /slot over the children")

  + min
    = /sys/weft (pails/q 'min)
    = /sys/lede (pails/t "Smallest /slot")

  + max
    = /sys/weft (pails/q 'max)
    = /sys/lede (pails/t "Largest /slot")

  + avg
    = /sys/weft (pails/q 'avg)
    = /sys/lede (pails/t "Mean of /slot")

  + any
    = /sys/weft (pails/q 'any)
    = /sys/lede (pails/t "Whether any child has /slot true")

  + all
    = /sys/weft (pails/q 'all)
    = /sys/lede (pails/t "Whether every child has /slot true")

  + where
    = /sys/weft (pails/q 'where)
    = /sys/lede (pails/t "Keep the children whose /key matches /value under /op")

  + sort
    = /sys/weft (pails/q 'sort)
    = /sys/lede (pails/t "Rank the children by /slot")

  + top
    = /sys/weft (pails/q 'top)
    = /sys/lede (pails/t "The /count largest by /slot")

  + latest
    = /sys/weft (pails/q 'latest)
    = /sys/lede (pails/t "The child with the largest /slot")

  + earliest
    = /sys/weft (pails/q 'earliest)
    = /sys/lede (pails/t "The child with the smallest /slot")

  + each
    = /sys/weft (pails/q 'each)
    = /sys/lede (pails/t "A derived slot per child: /left /op /right into /into")

  + lookup
    = /sys/weft (pails/q 'lookup)
    = /sys/lede (pails/t "Bring /take from the table row whose /match equals each child's /key")

  + distinct
    = /sys/weft (pails/q 'distinct)
    = /sys/lede (pails/t "The values /slot takes, with counts")

  + select
    = /sys/weft (pails/q 'select)
    = /sys/lede (pails/t "Keep only /slots")

  + by
    = /sys/weft (pails/q 'by)
    = /sys/lede (pails/t "Group by /key, then /op of /slot")

  + grid
    = /sys/weft (pails/q 'grid)
    = /sys/lede (pails/t "Rows by /row, a slot per /col, /op of /slot")

  + flatten
    = /sys/weft (pails/q 'flatten)
    = /sys/lede (pails/t "Every record below the root as a child keyed by its path")

  + merge
    = /sys/weft (pails/q 'merge)
    = /sys/lede (pails/t "The input's children plus every secondary input's")

  + gather
    = /sys/weft (pails/q 'gather)
    = /sys/lede (pails/t "The input with every secondary input nested under its slot name")

  + join
    = /sys/weft (pails/q 'join)
    = /sys/lede (pails/t "Each row gains /into: its /slots joined by /with")

  + match
    = /sys/weft (pails/q 'match)
    = /sys/lede (pails/t "The rows whose /key text contains, starts with or ends with /value")

  + split
    = /sys/weft (pails/q 'split)
    = /sys/lede (pails/t "Each row gains /into/1, /into/2: its /slot cut at /with")

  + date
    = /sys/weft (pails/q 'date)
    = /sys/lede (pails/t "Each row gains /into: its /slot text date as the natural YYYYMMDD")

  + except
    = /sys/weft (pails/q 'except)
    = /sys/lede (pails/t "The rows the view at /from does not have")

  + intersect
    = /sys/weft (pails/q 'intersect)
    = /sys/lede (pails/t "The rows the view at /from also has")

  + diff
    = /sys/weft (pails/q 'diff)
    = /sys/lede (pails/t "Added, removed and changed rows against the view at /from")

  + add
    = /sys/weft (pails/q 'add)
    = /sys/lede (pails/t "Add")

  + subtract
    = /sys/weft (pails/q 'subtract)
    = /sys/lede (pails/t "Subtract")

  + multiply
    = /sys/weft (pails/q 'multiply)
    = /sys/lede (pails/t "Multiply")

  + divide
    = /sys/weft (pails/q 'divide)
    = /sys/lede (pails/t "Divide")

  + pick
    = /sys/weft (pails/q 'pick)
    = /sys/lede (pails/t "Copy /from to /into on the root")

  + put
    = /sys/weft (pails/q 'put)
    = /sys/lede (pails/t "Set /into on the root to /value")

  + round
    = /sys/weft (pails/q 'round)
    = /sys/lede (pails/t "Rescale /slot to /places digits")

  + since
    = /sys/weft (pails/q 'since)
    = /sys/lede (pails/t "/slot minus /from")

  + between
    = /sys/weft (pails/q 'between)
    = /sys/lede (pails/t "Keep the children whose /slot lies within /from and /to")

  + amend
    = /sys/weft (pails/q 'amend)
    = /sys/lede (pails/t "Lay the notes at /views/notes over the input, with case stamps")

  + ask
    = /sys/weft (pails/q 'ask)
    = /sys/lede (pails/t "A model's answer to /prompt over the input, stamped with the input's case; the ask hand writes it")
