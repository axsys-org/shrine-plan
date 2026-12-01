' Standard cell registry; implementations live in stdlib/base.
- stdlib/base

+ weft/graph
  = /sys/lede (pails/t "Standard woven cells")

  + overlay
    = /sys/weft (pails/q 'overlay)
    = /sys/lede (pails/t "Standings (the input and standing/<key> slots; at x the record, at y its children too, at z everything beneath) as one picture: a virtual root per connected component, first how its standings meet (routes: the names from each standing to the name they met at, each hop labelled), then each unfolded as a world to /depth, slots forward, where it sits upward, what references it backward, every hop with its holder and world; a cell that reads a thing is a folder named after it, holding what it computes")

  + frontier
    = /sys/weft (pails/q 'frontier)
    = /sys/lede (pails/t "One level of the overlay")

  + union
    = /sys/weft (pails/q 'union)
    = /sys/lede (pails/t "What every world says about the input: facts by world, agreements, disagreements")
