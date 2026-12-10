const search = document.querySelector('.search');
const cards = [...document.querySelectorAll('[data-app]')];
if (search) {
  search.hidden = false;
  const input = search.querySelector('input');
  const empty = document.querySelector('[data-no-results]');
  const normalize = (text) => text.toLocaleLowerCase(document.documentElement.lang)
    .normalize('NFD').replace(/\p{Diacritic}/gu, '').replace(/\s+/g, ' ');
  const names = cards.map((card) => normalize(card.textContent));
  input.addEventListener('input', () => {
    const words = normalize(input.value.trim()).split(' ');
    cards.forEach((card, index) => { card.hidden = !words.every((word) => names[index].includes(word)); });
    empty.hidden = cards.some((card) => !card.hidden);
  });
}
