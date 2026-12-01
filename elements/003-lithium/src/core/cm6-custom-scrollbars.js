import { EditorView, ViewPlugin } from "@codemirror/view"

const scrollbarTheme = EditorView.theme({
  // === Native scrollbar suppression ===
  "& .cm-editor": {
    scrollbarWidth: "none",                    // Firefox
    msOverflowStyle: "none",                   // IE/Edge
  },
  "& .cm-editor::-webkit-scrollbar": {
    display: "none",                           // Chrome/Safari/Edge
  },
  "& .cm-scroller": {
    scrollbarWidth: "none",                    // Firefox
    msOverflowStyle: "none",                   // IE/Edge
    overflow: "auto !important",               // Allow scrolling but hide native bars
  },
  "& .cm-scroller::-webkit-scrollbar": {
    display: "none",                           // Chrome/Safari/Edge
  },
  "& .cm-content": {
    scrollbarWidth: "none",                    // Firefox
    msOverflowStyle: "none",                   // IE/Edge
  },
  "& .cm-content::-webkit-scrollbar": {
    display: "none",                           // Chrome/Safari/Edge
  },
  "& .cm-gutters": {
    scrollbarWidth: "none",                    // Firefox
    msOverflowStyle: "none",                   // IE/Edge
  },
  "& .cm-gutters::-webkit-scrollbar": {
    display: "none",                           // Chrome/Safari/Edge
  },

  // === Lithium custom scrollbars ===
  // Content padding to prevent overlap with scrollbars
  "& .cm-scroller[data-scrollbars='vertical'] .cm-content": {
    paddingRight: "11px",                      // 12px scrollbar + 2px spacing
  },
  "& .cm-scroller[data-scrollbars='horizontal'] .cm-content": {
    paddingBottom: "11px",                     // 12px scrollbar + 2px spacing
  },
  "& .cm-scroller[data-scrollbars='both'] .cm-content": {
    paddingRight: "11px",                      // 12px scrollbar + 2px spacing
    paddingBottom: "11px",                     // 12px scrollbar + 2px spacing
  },
  "& .cm-scroller-corner": {
    background: "var(--bg-secondary)",         // Match track background
    zIndex: "15",                              // Same z-index as tracks
    pointerEvents: "none",                     // No interaction
  },
  "& .cm-scroller-track-v": {
    top: "0",
    right: "0",
    width: "9px",                             // track width
    height: "100%",
    pointerEvents: "auto",
  },
  "& .cm-scroller-track-h": {
    bottom: "0",
    height: "9px",
    pointerEvents: "auto",
  },

  "& .cm-scroller-thumb": {
    position: "absolute",
    background: "var(--accent-alt-primary)",   // Lithium accent color
    borderRadius: "var(--border-radius-full)",
    cursor: "pointer",
    transition: "background-color 0.3s ease, border 0.3s ease"
  },
  "& .cm-scroller-thumb-v": {
    width: "6px",                              // thumb width
    left: "1px",                               // centers the 8px thumb in 12px track
    top: "2px",                                // 2px from top edge
    bottom: "2px",                             // 2px from bottom edge
  },
  "& .cm-scroller-thumb-h": {
    height: "6px",                             // thumb height
    left: "2px",                               // 2px from left edge
    right: "2px",                              // 2px from right edge
    top: "1px",                                // centers the 8px thumb in 12px track
  },

  // Hover state
  "& .cm-scroller-thumb:hover": {
    background: "var(--accent-primary)",       // brighter accent on hover
    border: "1px solid var(--accent-primary)",
  },
})

class CustomScrollbars {
  constructor(view) {
    this.view = view
    this.scroller = view.scrollDOM

    // Make sure scroller can contain absolute children
    const style = getComputedStyle(this.scroller)
    if (style.position === "static") {
      this.scroller.style.position = "relative"
    }

    // Create vertical scrollbar
    this.vTrack = this.createTrack("v")
    this.vThumb = this.createThumb("v")
    this.vTrack.appendChild(this.vThumb)
    this.scroller.appendChild(this.vTrack)

    // Create horizontal scrollbar
    this.hTrack = this.createTrack("h")
    this.hThumb = this.createThumb("h")
    this.hTrack.appendChild(this.hThumb)
    this.scroller.appendChild(this.hTrack)

    // Create corner element (shown when both scrollbars are visible)
    this.corner = this.createCorner()
    this.scroller.appendChild(this.corner)

    // Event listeners
    this.scroller.addEventListener("scroll", this.onScroll.bind(this), { passive: true })
    this.setupDrag(this.vThumb, "vertical")
    this.setupDrag(this.hThumb, "horizontal")
    this.setupTrackClick(this.vTrack, "vertical")
    this.setupTrackClick(this.hTrack, "horizontal")

    // Observe size changes
    this.resizeObserver = new ResizeObserver(() => this.updateBars())
    this.resizeObserver.observe(this.scroller)

    // Observe window resize for fixed positioning updates
    this.windowResizeHandler = () => this.updateBars()
    window.addEventListener('resize', this.windowResizeHandler)

    this.updateBars()
  }

  createTrack(axis) {
    const track = document.createElement("div")
    track.className = `cm-scroller-track cm-scroller-track-${axis}`
    return track
  }

  createThumb(axis) {
    const thumb = document.createElement("div")
    thumb.className = `cm-scroller-thumb cm-scroller-thumb-${axis}`
    return thumb
  }

  createCorner() {
    const corner = document.createElement("div")
    corner.className = "cm-scroller-corner"
    return corner
  }

  updateBars() {
    const rect = this.scroller.getBoundingClientRect()
    const { scrollHeight, clientHeight, scrollTop, scrollWidth, clientWidth, scrollLeft } = this.scroller

    // Get gutter width to position horizontal scrollbar correctly
    const gutters = this.scroller.querySelector('.cm-gutters')
    const gutterWidth = gutters ? gutters.offsetWidth : 0

    // Check if both scrollbars will be visible for corner padding
    const needsVertical = scrollHeight > clientHeight + 1
    const needsHorizontal = scrollWidth > clientWidth + 1

    // Update data attribute for CSS content padding
    if (needsVertical && needsHorizontal) {
      this.scroller.setAttribute('data-scrollbars', 'both')
    } else if (needsVertical) {
      this.scroller.setAttribute('data-scrollbars', 'vertical')
    } else if (needsHorizontal) {
      this.scroller.setAttribute('data-scrollbars', 'horizontal')
    } else {
      this.scroller.removeAttribute('data-scrollbars')
    }

    // Vertical scrollbar (fixed to right edge of scroller)
    this.vTrack.style.display = needsVertical ? "block" : "none"
    this.vTrack.style.position = "fixed"
    this.vTrack.style.top = `${rect.top}px`
    this.vTrack.style.right = `${Math.trunc(window.innerWidth - rect.right)}px`
    this.vTrack.style.height = `${rect.height}px`
    // Add bottom padding if horizontal scrollbar is visible
    if (needsHorizontal) {
      this.vTrack.style.height = `${rect.height - 9}px`
    }

    if (needsVertical) {
      const thumbHeight = Math.max(24, (clientHeight / scrollHeight) * clientHeight)
      // Available track height minus padding (2px top + 2px bottom) and corner adjustment
      const availableTrackHeight = clientHeight - 4 - (needsHorizontal ? 9 : 0)
      const maxThumbTop = availableTrackHeight - thumbHeight
      const thumbTop = (scrollTop / (scrollHeight - clientHeight)) * maxThumbTop

      this.vThumb.style.height = `${thumbHeight}px`
      this.vThumb.style.top = `${Math.max(2, Math.min(thumbTop + 2, maxThumbTop + 2))}px`
    }

    // Horizontal scrollbar (fixed to bottom, starts after gutters)
    this.hTrack.style.display = needsHorizontal ? "block" : "none"
    this.hTrack.style.position = "fixed"
    this.hTrack.style.bottom = `${Math.trunc(window.innerHeight - rect.bottom)}px`;
    this.hTrack.style.left = `${rect.left + gutterWidth}px`
    const contentWidth = clientWidth - gutterWidth
    this.hTrack.style.width = `${contentWidth}px`
    // Add right padding if vertical scrollbar is visible
    if (needsVertical) {
      this.hTrack.style.width = `${contentWidth - 9}px`
    }

    if (needsHorizontal) {
      const thumbWidth = Math.max(18, (contentWidth / scrollWidth) * contentWidth)
      // Available track width minus padding (2px left + 2px right) and corner adjustment
      const availableTrackWidth = contentWidth - 4 - (needsVertical ? 9 : 0)
      const maxThumbLeft = availableTrackWidth - thumbWidth
      const thumbLeft = (scrollLeft / (scrollWidth - clientWidth)) * maxThumbLeft

      this.hThumb.style.width = `${thumbWidth}px`
      this.hThumb.style.left = `${Math.max(2, Math.min(thumbLeft + 2, maxThumbLeft + 2))}px`
    }

    // Corner element (fills the gap when both scrollbars are visible)
    this.corner.style.display = (needsVertical && needsHorizontal) ? "block" : "none"
    if (needsVertical && needsHorizontal) {
      this.corner.style.position = "fixed"
      this.corner.style.bottom = `${Math.trunc(window.innerHeight - rect.bottom)}px`
      this.corner.style.right = `${Math.trunc(window.innerWidth - rect.right)}px`           
      this.corner.style.width = "9px"
      this.corner.style.height = "9px"
    }
  }

  onScroll() {
    this.updateBars()
  }

  setupTrackClick(track, axis) {
    track.addEventListener("pointerdown", (e) => {
      // Don't handle clicks on the thumb itself
      if (e.target !== track) return

      e.preventDefault()
      const rect = track.getBoundingClientRect()
      const { scrollHeight, clientHeight, scrollWidth, clientWidth } = this.scroller

      if (axis === "vertical") {
        const scrollable = scrollHeight - clientHeight
        const clickY = e.clientY - rect.top
        const trackHeight = rect.height
        const scrollRatio = clickY / trackHeight
        this.scroller.scrollTop = scrollRatio * scrollable
      } else {
        const scrollable = scrollWidth - clientWidth
        const clickX = e.clientX - rect.left
        const trackWidth = rect.width
        const scrollRatio = clickX / trackWidth
        this.scroller.scrollLeft = scrollRatio * scrollable
      }
    })
  }

  setupDrag(thumb, axis) {
    let startPos = 0
    let startScroll = 0

    const onPointerMove = (e) => {
      e.preventDefault()
      const delta = axis === "vertical" ? e.clientY - startPos : e.clientX - startPos
      const { scrollHeight, clientHeight, scrollWidth, clientWidth } = this.scroller

      // Check if both scrollbars are visible for proper constraints
      const needsVertical = scrollHeight > clientHeight + 1
      const needsHorizontal = scrollWidth > clientWidth + 1

      if (axis === "vertical") {
        const scrollable = scrollHeight - clientHeight
        // Thumb scrollable area accounts for padding and corner constraints
        let thumbScrollable = clientHeight - thumb.offsetHeight - 4 // 2px top + 2px bottom
        if (needsHorizontal) {
          thumbScrollable -= 9 // Additional constraint when horizontal scrollbar is visible
        }
        const newScroll = startScroll + (delta / thumbScrollable) * scrollable
        this.scroller.scrollTop = Math.max(0, Math.min(newScroll, scrollable))
      } else {
        const scrollable = scrollWidth - clientWidth
        // Thumb scrollable area accounts for padding and corner constraints
        let thumbScrollable = clientWidth - thumb.offsetWidth - 4 // 2px left + 2px right
        if (needsVertical) {
          thumbScrollable -= 9 // Additional constraint when vertical scrollbar is visible
        }
        const newScroll = startScroll + (delta / thumbScrollable) * scrollable
        this.scroller.scrollLeft = Math.max(0, Math.min(newScroll, scrollable))
      }
    }

    const onPointerUp = () => {
      document.removeEventListener("pointermove", onPointerMove)
      document.removeEventListener("pointerup", onPointerUp)
      thumb.style.pointerEvents = "auto"
    }

    thumb.addEventListener("pointerdown", (e) => {
      e.preventDefault()
      e.stopPropagation()

      startPos = axis === "vertical" ? e.clientY : e.clientX
      startScroll = axis === "vertical" ? this.scroller.scrollTop : this.scroller.scrollLeft

      // Adjust for thumb padding offset
      if (axis === "vertical") {
        const thumbTop = parseFloat(thumb.style.top) || 0
        startPos -= thumbTop - 2 // Remove the 2px top offset
      } else {
        const thumbLeft = parseFloat(thumb.style.left) || 0
        startPos -= thumbLeft - 2 // Remove the 2px left offset
      }

      thumb.style.pointerEvents = "none" // prevent text selection issues
      document.addEventListener("pointermove", onPointerMove)
      document.addEventListener("pointerup", onPointerUp, { once: true })
    })
  }

  update(update) {
    if (update.docChanged || update.viewportChanged || update.geometryChanged) {
      // Use requestAnimationFrame to avoid layout thrashing
      requestAnimationFrame(() => this.updateBars())
    }
  }

  destroy() {
    this.resizeObserver.disconnect()
    this.scroller.removeEventListener("scroll", this.onScroll)
    window.removeEventListener('resize', this.windowResizeHandler)
    this.vTrack.remove()
    this.hTrack.remove()
    this.corner.remove()
  }
}

export function customScrollbars() {
  return [
    scrollbarTheme,
    ViewPlugin.fromClass(CustomScrollbars)
  ]
}