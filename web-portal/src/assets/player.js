const choices = document.querySelector('#display-choice');
const yourName = document.querySelector('#your-name');
const guestName = document.querySelector('#guest-name');
const note = document.querySelector('#name-note');

function showTableNames() {
  const useUsername = choices.querySelector(':checked').value === 'username';
  yourName.textContent = useUsername ? 'boardrook' : 'Robin Vale';
  guestName.textContent = useUsername ? 'Robin' : 'Robin Moss';
  note.textContent = useUsername
    ? 'You chose a username, so Robin Moss can appear as Robin.'
    : 'Both Robins chose first names, so the table shows their full names.';
}

choices.addEventListener('change', showTableNames);
showTableNames();
choices.hidden = false;
