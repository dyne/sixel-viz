import { defineConfig } from 'vitepress'

const base = process.env.BASE_PATH || '/sixel-viz/'
const source = 'https://github.com/dyne/sixel-viz'

export default defineConfig({
  title: 'sixel-viz',
  description: 'View photos and video locally or over SSH. Run si where your files are and display them in a SIXEL-capable terminal.',
  lang: 'en',
  base,
  head: [['link', { rel: 'icon', href: base + 'dyne-mark.svg', type: 'image/svg+xml' }]],
  vite: { ssr: { noExternal: ['@dyne/vite-theme'] } },
  themeConfig: {
    logo: { src: '/dyne-mark.svg', alt: '' },
    nav: [
      { text: 'User guide', link: '/guide/', activeMatch: '^/guide/' },
      { text: 'Releases', link: source + '/releases' }
    ],
    socialLinks: [{ icon: 'github', link: source, ariaLabel: 'sixel-viz source on GitHub' }],
    sidebar: {
      '/guide/': [
        { text: 'Using si', items: [
          { text: 'Install and get started', link: '/guide/' },
          { text: 'View photos and video', link: '/guide/viewing' },
          { text: 'Terminal and output', link: '/guide/terminal' }
        ] },
        { text: 'Project', items: [
          { text: 'How SIXEL works', link: '/guide/sixel' },
          { text: 'Build from source', link: '/guide/build' }
        ] }
      ]
    },
    search: { provider: 'local' }
  }
})
