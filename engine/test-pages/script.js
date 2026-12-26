console.log('interactive test script: loaded');

var count = 0;
var countNode = document.getElementById('count');
var message = document.getElementById('message');
var status = document.getElementById('js-status');

function render(value) {
  count = value;
  countNode.textContent = String(count);
  countNode.style.color = count >= 0 ? '#2563eb' : '#dc2626';
  message.textContent = 'Counter updated to ' + count;
}

render(0);
status.textContent = 'Script ran; DOM and CSS are active.';
var divs = document.getElementsByTagName('div');
var domCount = document.getElementById('dom-count');
domCount.textContent = divs.length + ' div elements found';

document.getElementById('increase').addEventListener('click', function () {
  render(count + 1);
  console.log('counter increased:', count);
});

document.getElementById('decrease').addEventListener('click', function () {
  render(count - 1);
  console.log('counter decreased:', count);
});

document.getElementById('reset').addEventListener('click', function () {
  render(0);
  console.log('counter reset');
});

document.getElementById('hero-button').addEventListener('click', function () {
  var cards = document.querySelectorAll('.card');
  for (var i = 0; i < cards.length; i++) {
    cards[i].style.borderColor = i % 2 ? '#7c3aed' : '#2563eb';
  }
  message.textContent = 'Hero clicked: ' + cards.length + ' cards highlighted';
});

setTimeout(function () {
  message.textContent = 'Timer fired: script execution and layout updates are working.';
  var heading = document.querySelector('h1');
  heading.style.letterSpacing = '-1px';
  console.log('timer fired; viewport=' + innerWidth + 'x' + innerHeight);
}, 250);
