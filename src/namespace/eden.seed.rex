' The workspace's initial records. Services and behavior closures are wired
' by eden/boot; these files contain only data and load beneath the node root.
- vanes

+ .
  = /sys/lede (pails/t "Local workspace")
  = /sys/help (lore "Local workspace"
      ["Applications, published code and connections on this node."] [])

+ gov
  = /sys/lede (pails/t "Published views")
  = /sys/help (pails/t "Grove definitions and templates available to applications.")

+ app
  = /sys/lede (pails/t "Applications")
  = /sys/help (pails/t "Installed applications and their records.")

+ io
  = /sys/lede (pails/t "Connections")
  = /sys/help (pails/t "Live input and output services.")

  + http
    = /sys/lede (pails/t "HTTP server")
    = /sys/help (pails/t "Serves mounted applications and namespace requests.")

  + fs
    = /sys/lede (pails/t "Source mounts")
    = /sys/help (pails/t "Folders synchronized with the namespace.")

+ weft
  = /sys/lede (pails/t "Components")
  = /sys/help (pails/t "Registered components available to views.")

+ lib
  = /sys/lede (pails/t "Code library")
  = /sys/help (pails/t "Published modules and their definitions.")

+ kook
  = /sys/lede (pails/t "Behaviors")
  = /sys/help (pails/t "Registered behavior implementations.")

  + pact
    = /sys/lede (pails/t "Pact: application mounting.")
    = /sys/help (lore "Pact: application mounting." ["Pact: application mounting."] [])

  + hserve
    = /sys/lede (pails/t "HTTP request serving.")
    = /sys/help (lore "HTTP request serving." ["HTTP request serving."] [])

  + fs
    = /sys/lede (pails/t "Filesystem scan requests.")
    = /sys/help (lore "Filesystem scan requests." ["Filesystem scan requests."] [])

  + ward
    = /sys/lede (pails/t "Contract adoption.")
    = /sys/help (lore "Contract adoption." ["Contract adoption."] [])

  + command
    = /sys/lede (pails/t "Published command hands")
    = /sys/help (pails/t "Runs data requests and commits their results.")

  + fresh
    = /sys/lede (pails/t "Live references.")
    = /sys/help (lore "Live references." ["Live references."] [])

+ hello
  = /sys/lede (pails/t "Welcome")
  = /sys/help (pails/t "A greeting from Eden.")
  = message (pails/t "Hello from Eden.")
