<script setup>
import { ref } from 'vue'
import { withBase } from 'vitepress'
import gallery from '../../assets/gallery.webp'
import photo from '../../assets/photo.webp'

const folder = ref(true)
const guides = [
  { title: 'View photos and video', detail: 'Open a file, play a clip or browse a whole folder.', path: '/guide/viewing.html' },
  { title: 'Terminal and output', detail: 'View files over SSH, adjust the image size or save the SIXEL stream.', path: '/guide/terminal.html' },
  { title: 'How SIXEL works', detail: 'Follow a picture from the file to the terminal.', path: '/guide/sixel.html' }
]
</script>

<template>
  <div class="landing">
    <section class="intro" aria-labelledby="intro-title">
      <div class="pitch">
        <h1 id="intro-title">Photos and video <em>in your terminal.</em></h1>
        <p>Open a photo, play a clip or browse a folder, locally or over SSH. Run <code>si</code> on the machine where your files live. To see them, your local terminal only needs SIXEL support.</p>
        <a class="dyne-button" :href="withBase('/guide/')">Install si</a>
        <div class="downloads" aria-label="Installer downloads">
          <a :href="withBase('/install.sh')" download>Download Bash installer</a>
          <a :href="withBase('/install.ps1')" download>Download PowerShell installer</a>
        </div>
      </div>

      <figure class="example">
        <div class="terminal">
          <div class="command"><span aria-hidden="true">$</span> si {{ folder ? 'wildlife/' : 'wildlife/egret.jpg' }}</div>
          <div class="screen" aria-live="polite">
            <img v-if="folder" :src="gallery" width="640" height="240" alt="An egret beside a snake video thumbnail with a play symbol." />
            <img v-else class="single" :src="photo" width="600" height="450" alt="The egret photo rendered on its own in SIXEL." />
            <div class="captions">
              <span>29/11/26 18.5K wildlife/egret.jpg</span>
              <span v-if="folder">29/11/26 73.5K wildlife/snake.mp4</span>
            </div>
          </div>
        </div>
        <figcaption>
          <span>Output from <code>si</code></span>
          <div class="switch" role="group" aria-label="Choose an output example">
            <button type="button" :aria-pressed="folder" @click="folder = true">Folder</button>
            <button type="button" :aria-pressed="!folder" @click="folder = false">Single photo</button>
          </div>
        </figcaption>
      </figure>
    </section>

    <section class="manual" aria-labelledby="guide-title">
      <h2 id="guide-title">User guide</h2>
      <ul>
        <li v-for="guide in guides" :key="guide.path">
          <a :href="withBase(guide.path)">
            <span>{{ guide.title }}</span>
            <small>{{ guide.detail }}</small>
          </a>
        </li>
      </ul>
    </section>
    <footer>
      <a href="https://dyne.org/">Dyne.org foundation</a>
      <a :href="withBase('/guide/sixel.html#image-and-theme-credits')">Image and theme credits</a>
    </footer>
  </div>
</template>

<style scoped>
.landing { max-width: 88rem; padding: 0 clamp(1.25rem, 5vw, 5rem); margin: auto; }
.intro { display: grid; grid-template-columns: 0.95fr 1.25fr; gap: clamp(2rem, 4vw, 5rem); align-items: center; padding-block: clamp(3rem, 7vw, 7rem); }
h1, h2, .manual li span { font-family: var(--dyne-font-display); }
h1 { font-size: clamp(2.7rem, 4.6vw, 4.6rem); line-height: 1.02; font-weight: 700; letter-spacing: -0.04em; }
h1 em { display: block; color: var(--dyne-accent); font-style: normal; }
.downloads { display: flex; flex-wrap: wrap; gap: 0.4rem 1rem; margin-top: 1rem; font-size: 0.9rem; color: var(--dyne-accent); }
.downloads a { text-decoration: underline; text-underline-offset: 0.2em; }
.pitch p { max-width: 34ch; margin: 1.6rem 0; font-size: 1.13rem; line-height: 1.6; }
code, .terminal { font-family: var(--dyne-font-mono); }
figure { min-width: 0; margin: 0; }
.terminal { background: #171510; color: #fff0df; padding: clamp(0.85rem, 2vw, 1.6rem); border-radius: var(--dyne-radius); }
.command { display: flex; align-items: baseline; gap: 0.6em; padding-bottom: 1.2rem; font-size: clamp(0.95rem, 1.5vw, 1.2rem); }
.command span { color: #eab68a; }
.screen img { display: block; width: 100%; height: auto; aspect-ratio: 8 / 3; object-fit: contain; background: #171510; object-position: left; }
.captions { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); color: #e4d5c2; padding-top: 0.6rem; font-size: clamp(0.75rem, 1vw, 0.875rem); line-height: 1.5; gap: 0.5rem; overflow-wrap: anywhere; }
figcaption { display: flex; gap: 0.75rem; align-items: center; justify-content: space-between; margin-top: 0.8rem; color: var(--dyne-muted); font-size: 0.875rem; }
.switch { display: inline-flex; border: 1px solid var(--dyne-control-border); border-radius: var(--dyne-radius-pill); padding: 0.18rem; }
.switch button { min-height: 2.55rem; padding-inline: 0.85rem; border-radius: inherit; font-weight: 600; }
.switch button[aria-pressed=true] { background: var(--dyne-text); color: var(--dyne-bg); }
.switch button:hover:not([aria-pressed=true]) { background: var(--dyne-soft); color: var(--dyne-text); }
.manual { display: grid; grid-template-columns: 1fr 2fr; gap: 2rem; padding-block: 2.75rem; border-top: 2px solid var(--dyne-text); }
h2 { font-size: clamp(2rem, 3vw, 3.2rem); letter-spacing: -0.03em; line-height: 1.05; font-weight: 700; }
.manual ul { margin: 0; padding: 0; list-style: none; }
.manual li + li { border-top: 1px solid var(--dyne-border); }
.manual li a { display: block; padding-block: 1.1rem; }
.manual li:first-child a { padding-top: 0; }
.manual li span { font-weight: 700; font-size: clamp(1.25rem, 1.8vw, 1.55rem); }
.manual small { display: block; color: var(--dyne-muted); margin-top: 0.2rem; font-size: 1rem; }
.manual a:hover span, footer a:hover { text-decoration: underline; text-underline-offset: 0.2em; color: var(--dyne-accent); }
footer { display: flex; flex-wrap: wrap; justify-content: space-between; gap: 1rem; border-top: 1px solid var(--dyne-border); padding-block: 1.4rem; font-size: 0.92rem; color: var(--dyne-muted); }
@media (max-width: 800px) {
  .intro, .manual { grid-template-columns: 1fr; gap: 1.75rem; }
  h1 { font-size: clamp(2.45rem, 11vw, 3.4rem); }
  .intro { padding-block: 2.5rem; }
  .pitch p { max-width: 50ch; margin-block: 1rem; }
  .manual { padding-block: 2rem; }
}
@media (max-width: 360px) {
  figcaption { align-items: flex-start; flex-direction: column; }
}
</style>
